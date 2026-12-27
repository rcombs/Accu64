#include "accu64.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"
#include "refresh.h"
#include "rsp/rsp_beam_bank.h"
#include "scratch_code.h"
#include "sp_long_read_layout.h"
#include "test_policy.h"

#include <string.h>

enum {
    LRP_ID = 2536, LRP_MAGIC = 0x4c525031, /* LRP1 */
    LRP_SOURCE = ACCU_EXPANSION_BASE,
    LRP_BANK_BYTES = 4096, LRP_SKIP = 4088, LRP_OLD_ROWS = 256,
    LRP_HOLDOUT = 15, LRP_PROFILES = 16, LRP_COMPACT = 15,
    LRP_MATRIX = 12, LRP_FIRST_WIDE_LONG = 9,
    LRP_FRAGMENT = 3, LRP_FRAGMENT_REVERSE = 4, LRP_HALF_PACKET = 5,
    LRP_VISITS = 2,
    LRP_AUTO_REFRESH = 1u << 17, LRP_REFRESH_BANK = 1u << 16,
    LRP_STATUS_BUSY = 1u << 2, LRP_STATUS_FULL = 1u << 3,
    LRP_BAD_SETUP = 1, LRP_BAD_PHASE = 2, LRP_BAD_SAMPLE = 4,
    LRP_BAD_TERMINAL = 8, LRP_BAD_PAYLOAD = 16, LRP_BAD_TIMING = 32, LRP_BAD_PAIR = 64,
};
enum { LRP_BUSY, LRP_CURSOR, LRP_SPARSE, LRP_OBSERVERS };
enum { MEM, DRAM, RD_LEN, WR_LEN, STATUS };
enum { LRP_PACKED, LRP_SKIP_8, LRP_SKIP_128, LRP_SKIP_2048, LRP_SKIP_3968, LRP_SKIP_4080, LRP_SKIP_4088,
       LRP_FRAGMENT_SKIPS };
static const unsigned lrp_fragment_skips[LRP_FRAGMENT_SKIPS] = {0, 8, 128, 2048, 3968, 4080, LRP_SKIP};
enum { LRP_HALF_FIRST = LRP_PROFILES + 2 * LRP_FRAGMENT_SKIPS, LRP_HALF_ARMS = 3, LRP_HALF_ROWS = 64 };
static const unsigned lrp_half_offsets[LRP_HALF_ARMS] = {BBS_HALF_FIRST, BBS_HALF_ANCHOR, BBS_HALF_LAST};
#define LRP_MARKER 0x761bcc54u
#define LRP_SPAN (LRP_OLD_ROWS * LRP_BANK_BYTES + (LRP_OLD_ROWS - 1) * LRP_SKIP)
#define LRP_LIVE_STATE (*(struct lrp_work *)(uintptr_t)LRP_LIVE)

struct lrp_read { uint32_t lo, value, hi; };
struct lrp_work {
    uint32_t descriptor, reg, period, start, limit, mask, terminal;
    uint32_t edge[2], offer[2];
    struct lrp_read before, after;
    uint32_t seen;
};
struct lrp_band { int32_t lo, hi; };
struct lrp_row {
    uint32_t visit, profile, observer, source, width, rows, skip, end;
    uint32_t ri[2], flags, errors;
    struct lrp_work work;
    uint32_t settled[5], mi, pc, local_hash, first_word, last_word;
    struct lrp_band absolute;
    int32_t absolute_error;
};
struct lrp_packet {
    uint32_t magic, version, argument, stride, count, expected, flags, elapsed;
    uint32_t source, local, issue, tap, ri, video[3], pc, reserved;
    struct lrp_row rows[LRP_VISITS * LRP_PROFILES * LRP_OBSERVERS];
};
#define LRP_PACKET (*(struct lrp_packet *)ACCU_SCRATCH(probe_packet))

_Static_assert(sizeof(struct lrp_work) == LRP_BYTES &&
               offsetof(struct lrp_work, edge) == LRP_EDGE_LO &&
               offsetof(struct lrp_work, before) == LRP_BEFORE_LO &&
               offsetof(struct lrp_work, seen) == LRP_DONE &&
               sizeof(struct lrp_row) == 172 && offsetof(struct lrp_packet, rows) == 72 &&
               sizeof(struct lrp_packet) <= ACCU_probe_packet_BYTES, "LRP1 packet layout");
_Static_assert(LRP_CODE >= ACCU_SCRATCH_BASE && LRP_CODE + LRP_CODE_BYTES < LRP_LIVE &&
               LRP_LOCAL % 8 == 0 && LRP_SOURCE % 2048 == 0 &&
               LRP_SOURCE + LRP_SPAN + 8 < 0x800000, "LRP1 scratch and source placements");
_Static_assert(2 * LRP_FRAGMENT_SKIPS <= LRP_PROFILES, "Fragment matrix fits the LRP1 packet");
_Static_assert(BBS_SOURCE % 2048 == 0 && BBS_SOURCE + LRP_HALF_ROWS * LRP_BANK_BYTES + BBS_HALF_LAST + 8 <=
               ACCU_EXPANSION_FIXTURE_END, "The half-packet arms retain the BBS1 source placement");

extern const uint32_t accu_lrp_image[], accu_lrp_image_end[], accu_lrp_issue_pc[], accu_lrp_tap_pc[];
static volatile uint32_t *const lrp_sp = (void *)0xa4040000u;
static volatile uint32_t *const lrp_dmem = (void *)0xa4000000u;
static volatile uint32_t *const lrp_imem = (void *)0xa4001000u;
static volatile const uint32_t *const lrp_pc = (void *)0xa4080000u;
static volatile const uint32_t *const lrp_mi = (void *)0xa4300008u;
static volatile const uint32_t *const lrp_ri = (void *)0xa4700010u;
static volatile const uint32_t *const lrp_vi = (void *)0xa4400000u;

static uint32_t lrp_seed(uint32_t phys)
{
    return 0x574912a1u ^ (phys / 4 * 0x000112fbu);
}

static void lrp_capture(struct accu_result *r)
{
    (void)r;
    struct lrp_packet *const p = &LRP_PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    accu_probe_capture(LRP_ID, p, offsetof(struct lrp_packet, rows) + p->count * sizeof p->rows[0]);
}

static void lrp_geometry(struct lrp_row *r, unsigned profile)
{
    static const unsigned offsets[] = {0, 8, 128};
    static const unsigned counts[] = {8, 64, 8, 64, 32};
    if (profile >= LRP_HALF_FIRST) {
        r->source = BBS_SOURCE + lrp_half_offsets[profile - LRP_HALF_FIRST];
        r->width = LRP_BANK_BYTES;
        r->rows = LRP_HALF_ROWS;
    } else if (profile >= LRP_PROFILES) {
        const unsigned index = profile - LRP_PROFILES;
        /* Equal bytes within each count. The skip walks the same source
           start through different page and 128-byte parcel alignments. */
        r->source = LRP_SOURCE;
        r->width = LRP_BANK_BYTES;
        r->rows = index < LRP_FRAGMENT_SKIPS ? 64 : LRP_OLD_ROWS;
        r->skip = lrp_fragment_skips[index % LRP_FRAGMENT_SKIPS];
    } else {
        /* 2048 and 4096 preserve the start offset modulo 2 KiB. The 32-row
           control holds bytes constant with 64 rows of 2048. The holdout is
           #1108's width, count, source and skip with the same DMEM offset. */
        r->source = LRP_SOURCE + (profile == LRP_HOLDOUT ? 0 : offsets[profile % 3]);
        r->width = profile < 6 ? 2048 : 4096;
        r->rows = profile == LRP_HOLDOUT ? LRP_OLD_ROWS : counts[profile / 3];
        r->skip = profile == LRP_HOLDOUT ? LRP_SKIP : 0;
    }
    r->end = r->source + (r->rows - 1) * (r->width + r->skip) + r->width;
}

/* After a local wrap, each half-bank of a 2048-byte-row arm must contain
 * the matching half of the last two source rows. A 4096-byte row replaces
 * the entire bank. Check every word, including both sides of the wrap. */
static void lrp_payload(struct lrp_row *r)
{
    uint32_t hash = 2166136261u;
    const unsigned first = r->rows - LRP_BANK_BYTES / r->width;
    for (unsigned pos = 0; pos < LRP_BANK_BYTES; pos += 4) {
        const unsigned row = first + pos / r->width;
        const uint32_t phys = r->source + row * (r->width + r->skip) + pos % r->width;
        const uint32_t word = lrp_dmem[((LRP_LOCAL + pos) & 0xfff) / 4];
        r->errors += word != lrp_seed(phys);
        if (!pos)
            r->first_word = word;
        if (pos == LRP_BANK_BYTES - 4)
            r->last_word = word;
        hash = (hash ^ word) * 16777619u;
    }
    r->local_hash = hash;
    const volatile uint32_t *const source = (void *)(0xa0000000u | r->source);
    const unsigned stride = (r->width + r->skip) / 4;
    for (unsigned row = 0; row < r->rows; ++row) {
        const unsigned head = row * stride, tail = head + r->width / 4 - 1;
        r->errors += source[head] != lrp_seed(r->source + 4 * head);
        r->errors += source[tail] != lrp_seed(r->source + 4 * tail);
    }
    r->errors += source[(r->end - r->source) / 4] != lrp_seed(r->end);
    r->errors += lrp_imem[0] != LRP_MARKER || lrp_imem[1023] != ~LRP_MARKER;
    if (r->errors)
        r->flags |= LRP_BAD_PAYLOAD;
}

static void lrp_measure(struct lrp_row *r, unsigned visit, unsigned profile, unsigned observer)
{
    *r = (struct lrp_row){.visit = visit, .profile = profile, .observer = observer};
    lrp_geometry(r, profile);
    for (unsigned word = 0; word < LRP_BANK_BYTES / 4; ++word)
        lrp_dmem[word] = LRP_MARKER;
    lrp_sp[MEM] = LRP_LOCAL;
    lrp_sp[DRAM] = r->source;
    __asm__ volatile("sync" ::: "memory");

    const bool cursor = observer == LRP_CURSOR;
    const unsigned bytes = r->width * r->rows;
    /* Park through a fixed fraction of the data time. For long fragment
       transfers, phase the second regular visit half a period later to
       give a different enclosure of the same register transition. The
       compact wide-row cursor and the short 4080 cursor also use both
       cuts. The half-packet reverse cut shifts by 24 Count to sample past
       the ambiguous poll seen at +16. The period and RI anchor stay fixed. */
    const bool long_fragment = profile >= LRP_PROFILES && r->rows == LRP_OLD_ROWS;
    const bool compact_cursor = cursor && profile >= LRP_FIRST_WIDE_LONG && profile < LRP_MATRIX;
    const bool short_4080 = cursor && r->skip == 4080;
    const unsigned offset = !visit ? 0 : profile >= LRP_HALF_FIRST ? 24 :
        observer != LRP_SPARSE && (long_fragment || compact_cursor || short_4080) ? 16 : 0;
    LRP_LIVE_STATE = (struct lrp_work){
        .descriptor = (r->skip << 20) | ((r->rows - 1) << 12) | (r->width - 1),
        .reg = 0xa4040000u + 4 * (cursor ? DRAM : STATUS),
        .period = observer == LRP_SPARSE ? 96 : 32,
        .start = bytes * 3 / 32 + offset,
        .limit = bytes / 4 + 2048,
        .mask = cursor ? 0x00ffffffu : LRP_STATUS_BUSY,
        .terminal = cursor ? r->end : 0,
    };
    r->ri[0] = *lrp_ri;
    ((void (*)(struct lrp_work *))LRP_CODE)(&LRP_LIVE_STATE);
    r->work = LRP_LIVE_STATE;
    const struct lrp_work *const w = &r->work;
    const unsigned age = w->offer[0] - w->edge[1];
    if (!(w->seen & LRP_OFFERED) || w->edge[1] - w->edge[0] > 96 ||
        age < LRP_START_AGE || age > LRP_START_AGE + 24 || w->offer[1] - w->offer[0] > 64)
        r->flags |= LRP_BAD_PHASE;
    if (w->seen != (LRP_OFFERED | LRP_PREVIOUS | LRP_FOUND) ||
        w->after.lo - w->before.lo > w->period + 12 ||
        w->before.hi - w->before.lo > 24 || w->after.hi - w->after.lo > 24)
        r->flags |= LRP_BAD_SAMPLE;
    if (cursor) {
        if ((w->before.value & 7) || w->before.value < r->source || w->before.value >= r->end ||
            r->end - w->before.value > 512 ||
            (w->after.value & w->mask) != r->end)
            r->flags |= LRP_BAD_SAMPLE;
    } else if ((w->before.value & 0xf) != (1 | LRP_STATUS_BUSY) || (w->after.value & 0xf) != 1) {
        r->flags |= LRP_BAD_SAMPLE;
    }

    /* Cursor completion and BUSY retirement have separate launch visits.
       Wait for quiescence before sampling the final state or touching DMEM. */
    const uint32_t drain = TICKS_READ();
    while ((lrp_sp[STATUS] & (LRP_STATUS_BUSY | LRP_STATUS_FULL)) &&
           TICKS_READ() - drain < TICKS_FROM_MS(10)) {}
    r->ri[1] = *lrp_ri;
    for (unsigned i = 0; i < 5; ++i)
        r->settled[i] = lrp_sp[i];
    r->mi = *lrp_mi;
    r->pc = *lrp_pc;
    const uint32_t residual = (r->skip << 20) | 0xff8u;
    if ((r->settled[STATUS] & 0xf) != 1 || r->settled[MEM] != LRP_LOCAL ||
        r->settled[DRAM] != r->end || r->settled[RD_LEN] != residual ||
        r->settled[WR_LEN] != residual || (r->mi & 1) || r->pc != LRP_PACKET.pc ||
        !(r->ri[0] & LRP_AUTO_REFRESH) || ((r->ri[0] ^ r->ri[1]) & ~LRP_REFRESH_BANK))
        r->flags |= LRP_BAD_TERMINAL;
    if (!(r->settled[STATUS] & (LRP_STATUS_BUSY | LRP_STATUS_FULL)))
        lrp_payload(r);
}

static struct lrp_band lrp_duration(const struct lrp_row *r)
{
    const struct lrp_work *const w = &r->work;
    return (struct lrp_band){w->before.lo - w->offer[1], w->after.hi - w->offer[0]};
}

static struct lrp_band lrp_difference(struct lrp_band a, struct lrp_band b)
{
    return (struct lrp_band){a.lo - b.hi, a.hi - b.lo};
}

static void lrp_grade_band(struct lrp_packet *p, struct lrp_band measured, int lo, int hi)
{
    if (!accu_timing_overlaps(measured.lo, measured.hi, lo, hi))
        p->flags |= LRP_BAD_TIMING;
}

static void lrp_absolute(struct lrp_packet *p, struct lrp_row *r, struct lrp_band reference)
{
    if (!r || r->flags)
        return;
    const struct lrp_band measured = lrp_duration(r);
    r->absolute = reference;
    if (measured.hi < reference.lo)
        r->absolute_error = measured.hi - reference.lo;
    if (measured.lo > reference.hi)
        r->absolute_error = measured.lo - reference.hi;
    lrp_grade_band(p, measured, reference.lo, reference.hi);
}

static bool lrp_pair(struct lrp_packet *p, const struct lrp_row *const *rows, unsigned count)
{
    unsigned lo = 0, hi = UINT32_MAX;
    for (unsigned i = 0; i < count; ++i) {
        if (!rows[i] || rows[i]->flags || ((rows[i]->ri[0] ^ rows[0]->ri[0]) & ~LRP_REFRESH_BANK)) {
            p->flags |= LRP_BAD_PAIR;
            return false;
        }
        const struct lrp_work *const w = &rows[i]->work;
        const unsigned lower = w->offer[0] - w->edge[1], upper = w->offer[0] - w->edge[0];
        if (lower > lo)
            lo = lower;
        if (upper < hi)
            hi = upper;
    }
    if (lo <= hi)
        return true;
    p->flags |= LRP_BAD_PAIR;
    return false;
}

static void lrp_compare(struct lrp_packet *p, const struct lrp_row *a, const struct lrp_row *b, int lo, int hi)
{
    const struct lrp_row *const pair[] = {a, b};
    if (lrp_pair(p, pair, 2))
        lrp_grade_band(p, lrp_difference(lrp_duration(a), lrp_duration(b)), lo, hi);
}

/* Regular BUSY and cursor Count references use the envelope of the
   intersecting 0/+16 poll brackets on both original-console orders,
   with 6 Count of placement margin. The observed bracket already
   includes the offer and read uncertainty. In particular, 4080
   preserves the envelope of both observed cursor timing regimes. */
static const struct lrp_band long_reference[LRP_FRAGMENT_SKIPS][2] = {
    [LRP_PACKED]    = {{120269, 120311}, {120237, 120280}},
    [LRP_SKIP_8]    = {{121676, 121719}, {121661, 121703}},
    [LRP_SKIP_128]  = {{120332, 120375}, {120301, 120344}},
    [LRP_SKIP_2048] = {{120269, 120310}, {120237, 120280}},
    [LRP_SKIP_3968] = {{121165, 121207}, {121133, 121176}},
    [LRP_SKIP_4080] = {{122539, 122584}, {122509, 122566}},
    [LRP_SKIP_4088] = {{122669, 122711}, {122653, 122696}},
};

static void lrp_grade(struct lrp_packet *p)
{
    /* Preserve the established absolute widths outside the qualified
       wide cursor cuts. The signed checks retain their own uncertainty. */
    static const struct lrp_band bands[LRP_PROFILES] = {
        {1820, 1935}, {1890, 2000}, {1820, 1935},
        {14900, 15200}, {15400, 15750}, {14900, 15200},
        {3680, 3850}, {3740, 3900}, {3680, 3860},
        {29850, 30300}, {30350, 30900}, {29850, 30300},
        {14900, 15200}, {15180, 15450}, {14900, 15200},
        {122350, 123050},
    };
    static const struct lrp_band wide_cursor[] = {
        {30028, 30072}, {30572, 30616}, {30028, 30072},
    };
    const struct lrp_row *at[LRP_VISITS][LRP_PROFILES][LRP_OBSERVERS] = {0};
    for (unsigned i = 0; i < p->count; ++i) {
        struct lrp_row *const r = &p->rows[i];
        at[r->visit][r->profile][r->observer] = r;
        struct lrp_band reference = bands[r->profile];
        if (r->observer == LRP_CURSOR) {
            if (r->profile == LRP_HOLDOUT)
                reference = long_reference[LRP_SKIP_4088][LRP_CURSOR];
            if (r->profile >= LRP_FIRST_WIDE_LONG && r->profile < LRP_MATRIX)
                reference = wide_cursor[r->profile - LRP_FIRST_WIDE_LONG];
        }
        lrp_absolute(p, r, reference);
    }
    for (unsigned visit = 0; visit < LRP_VISITS; ++visit) {
        const struct lrp_row *(*const rows)[LRP_OBSERVERS] = at[visit];
        for (unsigned i = 0; i < (p->argument ? LRP_PROFILES : LRP_MATRIX); ++i) {
            /* Same transfer, different observer role or cadence. */
            if (p->argument || i >= LRP_FIRST_WIDE_LONG)
                lrp_compare(p, rows[i][LRP_BUSY], rows[i][LRP_CURSOR], -50, 50);
            if (p->argument)
                lrp_compare(p, rows[i][LRP_SPARSE], rows[i][LRP_BUSY], -60, 60);
        }
        const unsigned starts[] = {0, 6};
        for (unsigned i = 0; i < sizeof starts / sizeof *starts; ++i) {
            const unsigned short_arm = starts[i], long_arm = short_arm + 3;
            const struct lrp_row *const quartet[] = {
                rows[long_arm + 1][LRP_BUSY], rows[long_arm + 2][LRP_BUSY],
                rows[short_arm + 1][LRP_BUSY], rows[short_arm + 2][LRP_BUSY],
            };
            lrp_compare(p, rows[long_arm + 2][LRP_BUSY], rows[long_arm][LRP_BUSY], -48, 48);
            lrp_compare(p, quartet[0], quartet[1], 440, 610);
            if (lrp_pair(p, quartet, 4)) {
                const struct lrp_band long_cost = lrp_difference(lrp_duration(quartet[0]), lrp_duration(quartet[1]));
                const struct lrp_band short_cost = lrp_difference(lrp_duration(quartet[2]), lrp_duration(quartet[3]));
                lrp_grade_band(p, lrp_difference(long_cost, short_cost), 360, 610);
            }
        }
        if (p->argument) {
            /* Equal byte count, with 32 fewer logical row restarts. */
            lrp_compare(p, rows[12][LRP_BUSY], rows[3][LRP_BUSY], -48, 48);
            lrp_compare(p, rows[13][LRP_BUSY], rows[4][LRP_BUSY], -325, -190);
            lrp_compare(p, rows[14][LRP_BUSY], rows[5][LRP_BUSY], -48, 48);
        }
    }
}

static void lrp_grade_fragments(struct lrp_packet *p)
{
    /* Keep the established contrast centers and ranges. The 64-row
       BUSY absolute check also keeps its established band. */
    static const int centers[2][LRP_FRAGMENT_SKIPS] = {
        {30074, 30426, 30106, 30074, 30298, 30618, 30657},
        {120282, 121690, 120346, 120282, 121178, 122554, 122681},
    };
    struct lrp_row *at[LRP_VISITS][2][LRP_FRAGMENT_SKIPS][LRP_OBSERVERS] = {0};
    for (unsigned i = 0; i < p->count; ++i) {
        struct lrp_row *const r = &p->rows[i];
        const unsigned index = r->profile - LRP_PROFILES;
        at[r->visit][index / LRP_FRAGMENT_SKIPS][index % LRP_FRAGMENT_SKIPS][r->observer] = r;
    }

    for (unsigned visit = 0; visit < LRP_VISITS; ++visit)
        for (unsigned count = 0; count < 2; ++count) {
            struct lrp_row *(*const rows)[LRP_OBSERVERS] = at[visit][count];
            const int contrast_allowance = count ? 78 : 56;
            for (unsigned skip = 0; skip < LRP_FRAGMENT_SKIPS; ++skip) {
                struct lrp_row *const busy = rows[skip][LRP_BUSY];
                struct lrp_row *const cursor = rows[skip][LRP_CURSOR];
                const int nominal = centers[count][skip];
                if (count) {
                    lrp_absolute(p, busy, long_reference[skip][LRP_BUSY]);
                    lrp_absolute(p, cursor, long_reference[skip][LRP_CURSOR]);
                } else {
                    lrp_absolute(p, busy, (struct lrp_band){nominal - 56, nominal + 56});
                }
                lrp_compare(p, cursor, busy, -55, 55);
                lrp_compare(p, rows[skip][LRP_SPARSE], busy, -60, 60);
                if (skip) {
                    const int extra = nominal - centers[count][LRP_PACKED];
                    lrp_compare(p, busy, rows[LRP_PACKED][LRP_BUSY],
                                extra - contrast_allowance, extra + contrast_allowance);
                }
            }

            /* Keep row-start alignment fixed in the 128/3968 comparison,
               and the eight-byte rotation fixed in the 8/4088 comparison. */
            const int aligned = count ? 832 : 192;
            const int rotated = count ? 991 : 231;
            lrp_compare(p, rows[LRP_SKIP_3968][LRP_BUSY], rows[LRP_SKIP_128][LRP_BUSY],
                        aligned - contrast_allowance, aligned + contrast_allowance);
            lrp_compare(p, rows[LRP_SKIP_4088][LRP_BUSY], rows[LRP_SKIP_8][LRP_BUSY],
                        rotated - contrast_allowance, rotated + contrast_allowance);
            if (count)
                lrp_compare(p, rows[LRP_SKIP_4088][LRP_BUSY], rows[LRP_SKIP_4080][LRP_BUSY], 62, 192);
        }
}

static void lrp_grade_half(struct lrp_packet *p)
{
    for (unsigned visit = 0; visit < LRP_VISITS; ++visit) {
        struct lrp_row *const start = &p->rows[visit * LRP_HALF_ARMS];
        const struct lrp_row *const arms[] = {&start[0], &start[1], &start[2]};
        for (unsigned arm = 0; arm < LRP_HALF_ARMS; ++arm)
            lrp_absolute(p, &start[arm], (struct lrp_band){30288, 30360});
        if (!lrp_pair(p, arms, LRP_HALF_ARMS))
            continue;

        /* The middle slot is +64 in both traversal orders. A retirement
           near a poll can change the first clear sample by a whole period.
           Check for a difference resolved beyond the quiet reference. */
        const struct lrp_band anchor = lrp_duration(arms[1]);
        for (unsigned arm = 0; arm < LRP_HALF_ARMS; arm += 2)
            lrp_grade_band(p, lrp_difference(lrp_duration(arms[arm]), anchor), -12, 12);
    }
}

static void lrp_test(struct accu_result *r)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(r, ACCU_SKIP_TV_REGION);
        return;
    }
    const unsigned argument = accu_test_argument();
    if (argument == LRP_RDK_LAUNCH_FORWARD || argument == LRP_RDK_LAUNCH_REVERSE) {
        accu_rdk_sp_launch_reply(r, argument);
        return;
    }
    if (argument == LRP_RDK_CADENCE_FORWARD || argument == LRP_RDK_CADENCE_REVERSE) {
        accu_rdk_sp_full_cadence(r, argument);
        return;
    }
    if (argument >= LRP_RDK_CLEAR_FORWARD && argument <= LRP_RDK_CLEAR_COMPACT) {
        accu_rdk_sp_clear(r, argument);
        return;
    }
    if (argument == LRP_RDK_BOUNDARY_FORWARD || argument == LRP_RDK_BOUNDARY_REVERSE) {
        accu_rdk_sp_write_boundary(r, argument);
        return;
    }
    if (argument == LRP_RDK_REARM_FORWARD || argument == LRP_RDK_REARM_REVERSE) {
        accu_rdk_sp_tail_rearm(r, argument);
        return;
    }
    if (argument == LRP_RDK_STRIDE_FORWARD || argument == LRP_RDK_STRIDE_REVERSE) {
        accu_rdk_sp_rearm_stride(r, argument);
        return;
    }
    if (argument == LRP_RDK_WRITE_FORWARD || argument == LRP_RDK_WRITE_REVERSE) {
        accu_rdk_sp_write_service(r, argument);
        return;
    }
    const bool half = argument == LRP_HALF_PACKET;
    const bool fragment = argument == LRP_FRAGMENT || argument == LRP_FRAGMENT_REVERSE;
    const bool reverse = argument == 2 || argument == LRP_FRAGMENT_REVERSE;
    const unsigned bytes = (half ? LRP_HALF_ROWS * LRP_BANK_BYTES + BBS_HALF_LAST :
                            argument ? LRP_SPAN : 64 * 4096 + 128) + 8;
    const unsigned physical = half ? BBS_SOURCE : LRP_SOURCE;
    uint32_t *const source = accu_expansion_workspace(physical, bytes);
    if (!source) {
        accu_skip(r, ACCU_SKIP_RUNTIME_CONFIG);
        return;
    }
    if (!accu_probe_claim_sp_video(r))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_after_cleanup(lrp_capture);

    struct lrp_packet *const p = &LRP_PACKET;
    memset(p, 0, offsetof(struct lrp_packet, rows));
    p->magic = LRP_MAGIC;
    p->version = 3;
    p->argument = argument;
    p->stride = sizeof(struct lrp_row);
    const unsigned profiles = fragment ? 2 * LRP_FRAGMENT_SKIPS : LRP_PROFILES;
    p->expected = LRP_VISITS * (half ? LRP_HALF_ARMS : argument ? profiles * LRP_OBSERVERS : LRP_COMPACT);
    p->source = physical;
    p->local = LRP_LOCAL;
    p->issue = LRP_CODE + ((uintptr_t)accu_lrp_issue_pc - (uintptr_t)accu_lrp_image);
    p->tap = LRP_CODE + ((uintptr_t)accu_lrp_tap_pc - (uintptr_t)accu_lrp_image);
    p->pc = *lrp_pc;
    p->elapsed = TICKS_READ();
    p->ri = *lrp_ri;
    const size_t image_bytes = (uintptr_t)accu_lrp_image_end - (uintptr_t)accu_lrp_image;
    if (!(p->ri & LRP_AUTO_REFRESH) || accu_refresh_devices_busy() ||
        image_bytes > LRP_CODE_BYTES || !accu_probe_quiet_ntsc_video()) {
        p->flags = LRP_BAD_SETUP;
        goto finished;
    }
    p->video[0] = lrp_vi[0];
    p->video[1] = lrp_vi[9];
    p->video[2] = lrp_vi[10];
    if (p->video[0] || p->video[1] || p->video[2] != 0x03ff0000) {
        p->flags = LRP_BAD_SETUP;
        goto finished;
    }
    accu_install_code((void *)LRP_CODE, accu_lrp_image, image_bytes);
    for (unsigned i = 0; i < bytes / 4; ++i)
        source[i] = lrp_seed(physical + 4 * i);
    data_cache_hit_writeback_invalidate(source, bytes);
    lrp_imem[0] = LRP_MARKER;
    lrp_imem[1023] = ~LRP_MARKER;
    for (unsigned pass = 0; pass < LRP_VISITS; ++pass) {
        const unsigned visit = pass ^ reverse;
        const unsigned arms = p->expected / LRP_VISITS;
        for (unsigned serial = 0; serial < arms; ++serial) {
            const unsigned arm = visit ? arms - 1 - serial : serial;
            const unsigned profile = half ? LRP_HALF_FIRST + arm :
                argument ? arm / LRP_OBSERVERS + (fragment ? LRP_PROFILES : 0) :
                arm < LRP_MATRIX ? arm : LRP_FIRST_WIDE_LONG + arm - LRP_MATRIX;
            const unsigned observer = half ? LRP_BUSY : argument ? arm % LRP_OBSERVERS :
                arm < LRP_MATRIX ? LRP_BUSY : LRP_CURSOR;
            struct lrp_row *const row = &p->rows[p->count++];
            lrp_measure(row, visit, profile, observer);
            p->flags |= row->flags;
            if (row->settled[STATUS] & (LRP_STATUS_BUSY | LRP_STATUS_FULL))
                goto finished;
        }
    }
finished:
    if (p->count != p->expected)
        p->flags |= LRP_BAD_SETUP;
    else if (half)
        lrp_grade_half(p);
    else if (fragment)
        lrp_grade_fragments(p);
    else
        lrp_grade(p);
    accu_exact_scored(r, p->flags, LRP_BAD_TIMING);
}

static const struct accu_parameter_range lrp_ranges[] = {
    {1, 1, 1, "Long SP read matrix and 1 MiB holdout"},
    {2, 2, 1, "Long SP read matrix and 1 MiB holdout, reverse first"},
    {LRP_FRAGMENT, LRP_FRAGMENT, 1, "Long 64- and 256-row skip matrix"},
    {LRP_FRAGMENT_REVERSE, LRP_FRAGMENT_REVERSE, 1, "Long skip matrix, reverse first"},
    {LRP_HALF_PACKET, LRP_HALF_PACKET, 1, "Packed SP read around a half packet"},
    {LRP_RDK_CLEAR_FORWARD, LRP_RDK_CLEAR_COMPACT, 1, "RSC1"},
    {LRP_RDK_WRITE_FORWARD, LRP_RDK_WRITE_REVERSE, 1, "RSW1 outgoing SP write service"},
    {LRP_RDK_BOUNDARY_FORWARD, LRP_RDK_BOUNDARY_REVERSE, 1, "RWB1"},
    {LRP_RDK_REARM_FORWARD, LRP_RDK_REARM_REVERSE, 1, "RWB1 tail rearm"},
    {LRP_RDK_STRIDE_FORWARD, LRP_RDK_STRIDE_REVERSE, 1, "RWB1 contained SP row rearm by stride"},
    {LRP_RDK_CADENCE_FORWARD, LRP_RDK_CADENCE_REVERSE, 1, "RPF1 bounded SP register polls"},
    {LRP_RDK_LAUNCH_FORWARD, LRP_RDK_LAUNCH_REVERSE, 1, "RPL1 SP setup writes and first FULL reply"},
};
static const struct accu_parameters lrp_parameters = {
    .ranges = lrp_ranges, .range_count = sizeof lrp_ranges / sizeof *lrp_ranges,
};
const struct accu_test_meta accu_meta_2536 = {.parameters = &lrp_parameters};

ACCU_TEST_TABLE(accu_sp_long_read_tests) = {
    ACCU_EXPANSION_TEST(LRP_ID, "rsp.dma.long-read-page-overlap (Count)", lrp_test,
                        .flags = ACCU_TEST_QUIET, .meta = &accu_meta_2536),
    {0},
};
