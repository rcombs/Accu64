/* Follow MRQ3's three writes while moving the first DMA's RDRAM seam.
 * The second descriptor, RSP PCs and instruction stream stay fixed within
 * each placement comparison. The RSP Programmer's Guide, chapter 4,
 * specifies the COP0 register roles and eight-byte length granularity. */
#define LAST_PACKET_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.74.medium_last_packet")))
/* The post-capture grader and its tables live outside the RDP overlay window. */
#define LAST_PACKET_SCORE __attribute__((noipa, optimize("Os"), section(".accu64_scope_score.text")))

enum {
    LAST_PACKET_ID = 4142, LAST_PACKET_MAGIC = 0x4d525136, /* MRQ6 */
    LAST_PACKET_DELAY = 128,
};
enum { LAST_PACKET_LEGACY, LAST_PACKET_MEM_EARLY, LAST_PACKET_DRAM_EARLY };
enum { PACKET_MINUS_32, PACKET_MINUS_16, PACKET_MINUS_48, PACKET_SAME_PAGE, PACKET_LONGER, PACKET_PLACEMENTS };
enum {
    PACKET_SHORT_FIRST = 1, PACKET_SHORT_REVERSE, PACKET_LONG_FIRST, PACKET_LONG_REVERSE,
    PACKET_STROBE_FIRST, PACKET_STROBE_REVERSE, PACKET_HEAD_FIRST, PACKET_HEAD_REVERSE,
};
enum { PACKET_SHORT_START = 9, PACKET_SHORT_END = 32, PACKET_LONG_START = 9, PACKET_LONG_END = 56 };
static const uint16_t last_packet_sources[] = {SEAM, PAGE - 16, PAGE - 48, NOT_SEAM, SEAM};

struct last_packet_row {
    struct latch_row latch;
    uint32_t source_case, strobes, second_bytes, word;
    struct span beam, bank;
    uint32_t line, bank_before, bank_after;
};

enum { PACKET_MAX_ROWS = 500 };
_Static_assert(sizeof report + PACKET_MAX_ROWS * sizeof(struct last_packet_row) <= ACCU_probe_packet_BYTES &&
               PAGE + MAX_BYTES + 4 < QUEUE_SOURCE && sizeof(struct last_packet_row) == 512,
               "MRQ6 mailbox and separated source regions");

static LAST_PACKET_CODE unsigned last_packet_snapshot(struct last_packet_row *row, bool second)
{
    struct latch_row *const r = &row->latch;
    struct queue_row *const q = &r->dma;
    const uint32_t source = second ? q->source[1] : r->source;
    const unsigned target = second ? MEDIUM_QUEUE_LOCAL : MEDIUM_THIRD_LOCAL;
    const uint32_t seed = second ? QUEUE_SEED_RAM : THIRD_SEED_RAM;
    volatile const uint32_t *const ram = (void *)(uintptr_t)(0xa0000000u | source);
    volatile const uint32_t *const local = dmem + target / 4;
    uint32_t *const words = second ? r->second_words : r->third_words;
    const int limit = (second ? MAX_BYTES : LATCH_MAX_BYTES) / 4;
    uint32_t ram_hash = 2166136261u, local_hash = ram_hash;
    unsigned failure = 0;
    for (int i = -1; i <= limit; ++i) {
        const uint32_t before = ram[i], after = local[i];
        if (before != tag(seed, i))
            failure |= BAD_PAYLOAD;
        words[i + 1] = after;
        ram_hash = (ram_hash ^ before) * 16777619u;
        local_hash = (local_hash ^ after) * 16777619u;
    }
    if (second) {
        q->ram_hash[1] = ram_hash;
        q->local_hash[1] = local_hash;
    } else {
        r->ram_hash = ram_hash;
        r->local_hash = local_hash;
    }
    return failure;
}

static LAST_PACKET_CODE unsigned last_packet_launch(struct last_packet_row *row)
{
    struct latch_row *const r = &row->latch;
    struct queue_row *const q = &r->dma;
    struct medium_row setup = {.source = q->source[0]};
    if (!prime(&setup))
        return BAD_SETUP;
    q->before_status = setup.before_status;
    queue_data(q, 0, q->first_bytes, true);
    queue_data(q, 1, row->second_bytes, true);
    latch_seed(r);
    latch_stage(r, row->second_bytes);
    const unsigned probe = accu_medium_queue_probe - accu_medium_queue_rsp;
    const unsigned immediate = accu_medium_queue_immediate - accu_medium_queue_rsp;
    /* Reuse the original JR and delay slot for the two earlier cuts. This
       removes the two NOPs after the second offer, with both offer PCs fixed. */
    const bool early = q->slot < THIRD_MIN_SLOT;
    imem[immediate] = early ? accu_medium_queue_rsp[immediate + 2] : 0;
    if (early)
        dmem[MEDIUM_INPUT / 4 + 5] = queue_rsp_pc(accu_medium_queue_probe) - 4 * (q->slot - PACKET_SHORT_START);
    const unsigned before = accu_medium_third_tail_before - accu_medium_third_rsp;
    const unsigned after = accu_medium_third_tail_after - accu_medium_third_rsp;
    const unsigned target = MEDIUM_LOCAL + 4 * row->word;
    imem[probe + before] = (accu_medium_third_rsp[before] & 0xffff0000u) | target;
    imem[probe + after] = (accu_medium_third_rsp[after] & 0xffff0000u) | target;
    /* The retired instruction slots and all MFC0 observations remain in the
       image. Move only the selected write into the unused landing slot. */
    if (q->kind != LATCH_SHAM && row->strobes) {
        const unsigned write = accu_medium_third_writes - accu_medium_third_rsp +
                               (row->strobes == LAST_PACKET_DRAM_EARLY);
        imem[probe] = accu_medium_third_rsp[write];
        imem[probe + write] = 0;
    }
    fence();
    if (!third_quiet(q))
        return BAD_SETUP;

    /* Use the MRQ5 stopped-VI BANK gate. Its isolated pre-launch RI reads
       leave the inhibition interval and the entire RSP visit free of RI
       polls. The fixed scratch CPU image warms itself before the anchor.
       Its Cause bracket measures execution through the real RSP stalls. */
    phase_work.medium.clock = (struct medium_clock){0};
    phase_work.phase = (struct preoffer_phase){
        .anchor = PREOFFER_BANK, .policy = MEDIUM_PHASE_GUARDED, .delay = LAST_PACKET_DELAY,
    };
    third_run();
    const struct preoffer_phase *const phase = &phase_work.phase;
    row->beam = phase->beam;
    row->line = phase->line;
    row->bank = phase->refresh;
    row->bank_before = phase->bank_before;
    row->bank_after = phase->bank_after;
    unsigned failure = latch_observe(r, row->second_bytes, row->word);
    failure |= last_packet_snapshot(row, true) | last_packet_snapshot(row, false);
    if (vi[0] || (row->line & 0x3fe) != 8 || !preoffer_meta(row->bank_before, row->bank_after) ||
        (row->bank_before ^ row->bank_after) != PREOFFER_RI_BANK ||
        !(row->bank_after & PREOFFER_RI_BANK) ||
        !accu_timing_in_range(row->bank.hi - row->bank.lo, 1, 96) ||
        !accu_timing_in_range(q->clock.release.lo - row->bank.hi - LAST_PACKET_DELAY, 0, 12))
        failure |= BAD_APERTURE;
    if (q->sp_rd != 0xff8 || q->sp_wr != 0xff8)
        failure |= BAD_SP;
    return third_finish(q, failure);
}

/* START MRQ6 SCORE */
enum {
    PACKET_BAD_FULL_BEFORE = 1 << 7, PACKET_BAD_FULL_AFTER = 1 << 8,
    PACKET_BAD_DRAM_BEFORE = 1 << 9, PACKET_BAD_DRAM_AFTER = 1 << 10,
    PACKET_BAD_ROUTE_ADDRESS = 1 << 11, PACKET_BAD_ROUTE_DATA = 1 << 12,
};
enum { PACKET_NO_READ, PACKET_REPEAT_SECOND, PACKET_AT_SECOND, PACKET_SECOND_AT_THIRD, PACKET_AT_THIRD };

struct packet_cuts { uint8_t length, dram, local; };
static const struct packet_cuts packet_short_cuts[] = {
    [LAST_PACKET_LEGACY] = {9, 12, 13},
    [LAST_PACKET_MEM_EARLY] = {10, 11, 19},
    [LAST_PACKET_DRAM_EARLY] = {9, 19, 11},
};
static const struct packet_cuts packet_long_cuts[] = {
    [LAST_PACKET_LEGACY] = {26, 29, 30},
    [LAST_PACKET_MEM_EARLY] = {27, 28, 36},
    [LAST_PACKET_DRAM_EARLY] = {25, 36, 28},
};

static unsigned last_packet_offset(unsigned source, unsigned bytes)
{
    const unsigned first_page = PAGE - source % PAGE;
    const unsigned final_page = bytes <= first_page ? 0 : first_page;
    return final_page + ((bytes - final_page - 1) / 128) * 128;
}

static unsigned last_packet_route(const struct last_packet_row *row)
{
    const struct queue_row *const q = &row->latch.dma;
    if (q->kind != LATCH_OFFER)
        return PACKET_NO_READ;
    const bool in_page = row->source_case == PACKET_SAME_PAGE;
    const bool long_first = q->first_bytes == MAX_BYTES;
    if (in_page && !long_first)
        return PACKET_AT_THIRD;
    const struct packet_cuts cuts = (long_first && !in_page ? packet_long_cuts : packet_short_cuts)[row->strobes];
    if (q->slot < cuts.length)
        return PACKET_NO_READ;
    if (q->slot < cuts.local)
        return q->slot < cuts.dram ? PACKET_REPEAT_SECOND : PACKET_AT_SECOND;
    return q->slot < cuts.dram ? PACKET_SECOND_AT_THIRD : PACKET_AT_THIRD;
}

static unsigned last_packet_grade_route(const struct last_packet_row *row)
{
    const struct latch_row *const r = &row->latch;
    const struct queue_row *const q = &r->dma;
    const unsigned route = last_packet_route(row);
    const bool new_mem = route == PACKET_AT_THIRD || route == PACKET_SECOND_AT_THIRD;
    const bool new_dram = route == PACKET_AT_THIRD || route == PACKET_AT_SECOND;
    const unsigned transfer = route == PACKET_NO_READ ? row->second_bytes : r->bytes;
    unsigned failure = 0;
    if (q->sp_mem != (new_mem ? MEDIUM_THIRD_LOCAL : MEDIUM_QUEUE_LOCAL) + transfer ||
        q->sp_dram != (new_dram ? r->source : q->source[1]) + transfer)
        failure |= PACKET_BAD_ROUTE_ADDRESS;
    for (int i = -1; i <= MAX_BYTES / 4; ++i) {
        uint32_t seed = i >= 0 && i < (int)row->second_bytes / 4 ? QUEUE_SEED_RAM : QUEUE_SEED_LOCAL;
        if (route == PACKET_AT_SECOND && i >= 0 && i < (int)r->bytes / 4)
            seed = THIRD_SEED_RAM;
        if (r->second_words[i + 1] != tag(seed, i))
            failure |= PACKET_BAD_ROUTE_DATA;
    }
    for (int i = -1; i <= LATCH_MAX_BYTES / 4; ++i) {
        uint32_t seed = THIRD_SEED_LOCAL;
        if (new_mem && i >= 0 && i < (int)r->bytes / 4)
            seed = new_dram ? THIRD_SEED_RAM : QUEUE_SEED_RAM;
        if (r->third_words[i + 1] != tag(seed, i))
            failure |= PACKET_BAD_ROUTE_DATA;
    }
    return failure;
}

static unsigned last_packet_grade_word(const struct last_packet_row *row)
{
    const struct latch_row *const r = &row->latch;
    const struct queue_row *const q = &r->dma;
    const bool long_first = q->first_bytes == MAX_BYTES;
    const bool in_page = row->source_case == PACKET_SAME_PAGE;
    const unsigned first_split = long_first && !in_page ? 28 : 11;
    const uint32_t old = tag(SEED_LOCAL, row->word);
    if (q->kind != LATCH_OFFER)
        return 0;
    if (q->slot >= first_split && q->slot <= first_split + 2) {
        const bool already_public = in_page && !long_first;
        if (!already_public || row->word == q->first_bytes / 4 - 1) {
            const uint32_t after_word = already_public ? tag(SEED_RAM, row->word) : old;
            if (r->taps.tail_before != old || r->taps.tail_after != after_word)
                return BAD_WORD;
        }
    }
    if (!row->strobes && long_first && !in_page && q->slot == 36 &&
        row->word == q->first_bytes / 4 - 1 && r->taps.tail_before != old)
        return BAD_WORD;
    return 0;
}

#include "rdp_medium_last_packet_progress.inc"

static LAST_PACKET_SCORE unsigned last_packet_grade(const struct last_packet_row *row)
{
    return last_packet_grade_route(row) | last_packet_grade_word(row) | last_packet_grade_progress(row);
}
/* END MRQ6 SCORE */

static LAST_PACKET_CODE void last_packet_key(struct last_packet_row *r, bool long_first, unsigned placement,
                                             unsigned slot, unsigned kind, unsigned strobes, bool head)
{
    *r = (struct last_packet_row){0};
    struct queue_row *const q = &r->latch.dma;
    r->source_case = placement;
    r->strobes = strobes;
    q->first_bytes = sizes[long_first ? READ_200 : READ_72] +
                     (placement == PACKET_LONGER ? 8 : 0);
    r->second_bytes = sizes[long_first ? READ_72 : READ_200];
    q->slot = slot;
    q->kind = kind;
    const uint32_t base = PhysicalAddr(ACCU_SCRATCH(medium_rows));
    const unsigned source = last_packet_sources[placement];
    q->source[0] = base + source;
    q->source[1] = base + QUEUE_SOURCE;
    r->latch.source = base + THIRD_SOURCE;
    r->latch.bytes = THIRD_BYTES;
    r->latch.marker = LATCH_LEGACY_TAIL;
    /* The read breaks at the page seam and after each 128-byte parcel.
       Sample the last parcel's first word independently of its tail. */
    r->word = head ? last_packet_offset(q->source[0], q->first_bytes) / 4 : q->first_bytes / 4 - 1;
}

static LAST_PACKET_CODE unsigned last_packet_compact(struct last_packet_row *rows)
{
    unsigned count = 0;
    for (unsigned length = 0; length < 2; ++length) {
        const unsigned limit = length ? PACKET_PLACEMENTS - 1 : PACKET_PLACEMENTS;
        const unsigned center = length ? 29 : 12;
        for (unsigned place = 0; place < limit; ++place) {
            const unsigned cut = place == PACKET_SAME_PAGE ? 12 : center;
            for (unsigned slot = cut - 1; slot <= cut + 1; ++slot)
                last_packet_key(&rows[count++], length, place, slot, LATCH_OFFER, 0, false);
        }
        last_packet_key(&rows[count++], length, PACKET_MINUS_32, center - 1, LATCH_OFFER, LAST_PACKET_DRAM_EARLY, false);
        last_packet_key(&rows[count++], length, PACKET_MINUS_32, center + 1, LATCH_OFFER, LAST_PACKET_MEM_EARLY, false);
        last_packet_key(&rows[count++], length, PACKET_MINUS_32, center + 1, LATCH_OFFER, 0, true);
        last_packet_key(&rows[count++], length, PACKET_MINUS_32, center, LATCH_SHAM, 0, false);
        last_packet_key(&rows[count++], length, PACKET_MINUS_32, center, LATCH_ADDRESS, LAST_PACKET_MEM_EARLY, false);
    }
    last_packet_key(&rows[count++], true, PACKET_MINUS_32, 36, LATCH_OFFER, 0, false);
    return count;
}

static LAST_PACKET_CODE unsigned last_packet_schedule(struct last_packet_row *rows, unsigned scope)
{
    if (!scope)
        return last_packet_compact(rows);
    unsigned count = 0;
    const bool strobes = scope >= PACKET_STROBE_FIRST && scope < PACKET_HEAD_FIRST;
    const bool head = scope >= PACKET_HEAD_FIRST;
    const bool long_only = scope == PACKET_LONG_FIRST || scope == PACKET_LONG_REVERSE;
    for (unsigned length = long_only; length <= (long_only || strobes || head); ++length) {
        const unsigned limit = length ? PACKET_PLACEMENTS - 1 : PACKET_PLACEMENTS;
        for (unsigned place = 0; place < limit; ++place) {
            const bool in_page = place == PACKET_SAME_PAGE;
            const unsigned lo = strobes && length && !in_page ? 23 :
                                length ? PACKET_LONG_START : PACKET_SHORT_START;
            const unsigned hi = strobes ? length && !in_page ? 40 : 24 :
                                head ? length ? in_page ? 30 : 48 : 26 :
                                length ? PACKET_LONG_END : PACKET_SHORT_END;
            for (unsigned slot = lo; slot <= hi; ++slot)
                for (unsigned write = 0; write <= (strobes ? LAST_PACKET_DRAM_EARLY : 0); ++write)
                    last_packet_key(&rows[count++], length, place, slot, LATCH_OFFER, write, head);
            last_packet_key(&rows[count++], length, place, SETTLED_SLOT, LATCH_OFFER, 0, head);
            last_packet_key(&rows[count++], length, place, lo, LATCH_SHAM, 0, head);
            last_packet_key(&rows[count++], length, place, lo, LATCH_ADDRESS, 0, head);
            last_packet_key(&rows[count++], length, place, hi, LATCH_ADDRESS, 0, head);
            if (strobes) {
                const unsigned edge = length && !in_page ? 29 : 12;
                last_packet_key(&rows[count++], length, place, edge, LATCH_ADDRESS, LAST_PACKET_MEM_EARLY, false);
            }
        }
    }
    return count;
}

static LAST_PACKET_CODE void last_packet_release(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    const unsigned scope = accu_test_argument();
    const bool reverse = scope && !(scope % 2);
    memset(&report, 0, sizeof report);
    struct last_packet_row *const rows = (void *)report.row;
    const unsigned count = last_packet_schedule(rows, scope);
    const size_t bytes = sizeof report + count * sizeof *rows;
    report.magic = LAST_PACKET_MAGIC;
    report.version = 7;
    report.count = count;
    report.stride = sizeof *rows;
    if (third_phase_install(true, NULL)) {
        for (unsigned i = 0; i < count; ++i) {
            struct last_packet_row *const r = &rows[reverse ? count - i - 1 : i];
            struct queue_row *const q = &r->latch.dma;
            q->sequence = ++report.complete;
            q->visit = reverse;
            q->flags = last_packet_launch(r);
            report.flags |= q->flags;
            if (q->flags & (BAD_SETUP | BAD_APERTURE))
                break;
        }
    }
    if (report.complete != report.count)
        report.flags |= BAD_SETUP;
    for (unsigned i = 0; i < report.complete; ++i) {
        struct last_packet_row *const r = &rows[reverse ? count - i - 1 : i];
        if (!(r->latch.dma.flags & (BAD_SETUP | BAD_APERTURE)))
            r->latch.dma.flags |= last_packet_grade(r);
        report.flags |= r->latch.dma.flags;
    }
    data_cache_hit_writeback(&report, bytes);
    accu_probe_capture(LAST_PACKET_ID, &report, bytes);
    accu_exact(result, report.flags, 0);
}

static const struct accu_parameter_range last_packet_ranges[] = {
    {PACKET_SHORT_FIRST, PACKET_SHORT_REVERSE, 1, "Short predecessor, forward and reverse"},
    {PACKET_LONG_FIRST, PACKET_LONG_REVERSE, 1, "Long predecessor, forward and reverse"},
    {PACKET_STROBE_FIRST, PACKET_STROBE_REVERSE, 1, "Separate early MEM_ADDR and DRAM_ADDR strobes"},
    {PACKET_HEAD_FIRST, PACKET_HEAD_REVERSE, 1, "First word of the final parcel, forward and reverse"},
};
static const struct accu_parameters last_packet_parameters = {
    .ranges = last_packet_ranges, .range_count = sizeof last_packet_ranges / sizeof *last_packet_ranges,
};
const struct accu_test_meta accu_meta_4142 = {.parameters = &last_packet_parameters};
ACCU_TEST_TABLE(accu_sp_last_packet_tests) = {
    {LAST_PACKET_ID, "rsp.dma.read-last-packet-release", last_packet_release,
     .flags = ACCU_TEST_QUIET, .meta = &accu_meta_4142},
    {0},
};
