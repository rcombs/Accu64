#include "cpu/count_phase.h"
#include "object_reset_store_layout.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp/rdp_vi.h"
#include "rdram_fixtures.h"
#include "refresh.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <rdk.h>

enum { ID = 2430, MAGIC = 0x4f4d5331, /* OMS1 */ VISITS = 2, MODES = 2 };
enum { MIXED, NONMONOTONE_SW, CONTIGUOUS_SW, FORMS };
enum { RESIDENT, CLEAN, DIRTY, STATES };
enum { CLOSED, VISIBLE };
enum {
    FULL_PROFILE = 1, LENGTHS = 3, CELLS = FORMS * LENGTHS * STATES,
    BAD_DEVICE = 1, BAD_EDGE = 2, BAD_TAG = 4, BAD_DATA = 8, BAD_PHASE = 16,
    MONOTONE_MASK = 0x7f, ORIGINAL_MASK = 0xbf, CONTROL = 0x13016,
    H_OPEN = 0x006c02ec, V_PASS = 0x002501ff,
    TARGET_BYTE = 0x35, VICTIM_BYTE = 0x97, SCREEN_BYTE = 0x4a,
};
#define WORD_FILL(byte) ((uint32_t)(byte) * 0x01010101u)

struct store {
    uint8_t slot, offset;
    uint32_t instruction;
};
enum { SW = 0xac820000, SH = 0xa4820000, SWC1 = 0xe4840000 };
static const struct store stores[] = {
    {1,   0x7c, SH}, {42,  0x08, SH}, {46,  0x10, SW},
    {58,  0x28, SWC1}, {64,  0x30, SWC1}, {109, 0x58, SW}, {111, 0x40, SH},
};
static const unsigned lengths[LENGTHS] = {1, 8, OMS_MAX_RECORDS};
static const struct { uint8_t form, records, state; } default_cells[] = {
    {MIXED, 1, DIRTY}, {MIXED, 8, DIRTY},
    {NONMONOTONE_SW, 1, DIRTY}, {NONMONOTONE_SW, 8, DIRTY},
};
enum { DEFAULT_CELLS = sizeof default_cells / sizeof *default_cells };

struct sample {
    uint32_t stamp[6], first, last_open, last_close, ordered, edge[2], beam[2], ri[2];
    uint32_t prime, stack, old_victim[2], new_victim[2], old_target[2];
};
struct live {
    struct sample sample;
    uint32_t mask, dirty, phase, first_offset, saved_tag[2];
    uint64_t saved_regs[8];
    uint32_t pre[OMS_MAX_RECORDS][OMS_LINES], post[OMS_MAX_RECORDS][OMS_LINES];
    uint32_t last_line, drain_close, drain_word;
};
struct row {
    uint32_t visit, mode, form, records, state, phase, cycles, flags;
    uint32_t pre_tags[2], post_tags[2], target_words[2], errors;
    struct sample sample;
    uint32_t drain_close, drain_word;
};
struct packet {
    uint32_t magic, version, stride, complete, flags, elapsed;
    uint32_t code, body, target, victim, screen, record_bytes, body_slots, full;
    uint32_t vi[MODES][10];
    struct row rows[VISITS * MODES * CELLS];
};

enum {
    ACCU_oms_code_OFFSET = OMS_CODE - ACCU_SCRATCH_BASE, ACCU_oms_code_BYTES = OMS_CODE_BYTES,
    ACCU_oms_live_OFFSET = OMS_LIVE - ACCU_SCRATCH_BASE, ACCU_oms_live_BYTES = OMS_LIVE_BYTES,
    ACCU_oms_target_OFFSET = OMS_TARGET - 16 - ACCU_SCRATCH_BASE,
    ACCU_oms_target_BYTES = OMS_MAX_RECORDS * OMS_RECORD_BYTES + 32,
    ACCU_oms_victim_OFFSET = OMS_VICTIM - 16 - ACCU_SCRATCH_BASE,
    ACCU_oms_victim_BYTES = ACCU_oms_target_BYTES,
};
ACCU_SCRATCH_CHECK(oms_code, OMS_CODE_BYTES, 32);
ACCU_SCRATCH_CHECK(oms_live, sizeof(struct live), 16);
ACCU_SCRATCH_CHECK(oms_target, ACCU_oms_target_BYTES, 16);
ACCU_SCRATCH_CHECK(oms_victim, ACCU_oms_victim_BYTES, 16);
ACCU_SCRATCH_BEFORE(oms_code, oms_live);
ACCU_SCRATCH_BEFORE(oms_live, oms_target);
ACCU_SCRATCH_BEFORE(oms_target, oms_victim);
ACCU_SCRATCH_BEFORE(oms_victim, fill_geometry_far);
ACCU_SCRATCH_BEFORE(fill_geometry_far, probe_packet);
_Static_assert(((OMS_TARGET ^ OMS_VICTIM) & 0x1fff) == 0 &&
               (OMS_TARGET >> 20) == (OMS_VICTIM >> 20) &&
               ((ACCU_SCRATCH_BASE + ACCU_fill_geometry_far_OFFSET) >> 20) != (OMS_TARGET >> 20),
               "Same-index, same-region victims and a separate VI region");
_Static_assert(sizeof(struct sample) == OMS_SAMPLE_BYTES && offsetof(struct sample, ordered) == OMS_ORDERED &&
               offsetof(struct sample, old_target) == OMS_OLD_TARGET &&
               offsetof(struct live, phase) == OMS_PHASE && offsetof(struct live, saved_regs) == OMS_SAVED_REGS &&
               offsetof(struct live, pre) == OMS_PRE && offsetof(struct live, post) == OMS_POST &&
               offsetof(struct live, last_line) == OMS_LAST_LINE &&
               offsetof(struct live, drain_close) == OMS_DRAIN_CLOSE &&
               offsetof(struct live, drain_word) == OMS_DRAIN_WORD &&
               offsetof(struct packet, rows) == 136 && sizeof(struct row) == 164 &&
               sizeof(struct packet) <= ACCU_probe_packet_BYTES, "Mixed-store report and assembly layout");

extern const uint32_t oms_image[];
static volatile uint32_t *const vi = (void *)0xa4400000u;
#define LIVE (*(struct live *)UncachedAddr(ACCU_SCRATCH(oms_live)))
#define PACKET (*(struct packet *)ACCU_SCRATCH(probe_packet))

static unsigned footprint(unsigned form)
{
    return form == CONTIGUOUS_SW ? MONOTONE_MASK : ORIGINAL_MASK;
}

static unsigned offset_at(unsigned form, unsigned index)
{
    return form == CONTIGUOUS_SW ? 16 * index : stores[index].offset;
}

static void install(unsigned form)
{
    volatile uint32_t *const body = UncachedAddr((void *)(OMS_CODE + OMS_BODY));
    for (unsigned i = 0; i < sizeof stores / sizeof *stores; ++i) {
        const unsigned opcode = form == MIXED ? stores[i].instruction : SW;
        body[stores[i].slot - 1] = opcode | offset_at(form, i);
    }
    __asm__ volatile("sync" ::: "memory");
    inst_cache_hit_invalidate((void *)(OMS_CODE + OMS_BODY), OMS_WORDS * 4);
}

static bool prepare_video(uint32_t screen)
{
    /* The scanout start below settles the programmed geometry through
       a full empty field before installing either observed window. */
    vi[0] = 0;
    vi[5] = 0x03e52239;
    vi[6] = 525;
    vi[7] = 3093;
    vi[8] = 0x0c150c15;
    vi[1] = screen;
    vi[2] = 320;
    vi[3] = 1023;
    vi[11] = 0x000e0204;
    vi[12] = 0x200;
    vi[13] = 0x400;
    return accu_vi_start_scanout(CONTROL, 0, V_PASS);
}

static bool mode_snapshot(unsigned mode, uint32_t screen)
{
    static const unsigned registers[] = {0, 1, 2, 6, 7, 8, 9, 10, 12, 13};
    uint32_t *const state = PACKET.vi[mode];
    for (unsigned i = 0; i < sizeof registers / sizeof *registers; ++i)
        state[i] = vi[registers[i]];
    return state[0] == CONTROL && state[1] == screen && state[2] == 320 &&
           state[3] == 525 && state[4] == 3093 && state[5] == 0x0c150c15 &&
           state[6] == (mode == VISIBLE ? H_OPEN : 0) && state[7] == V_PASS &&
           state[8] == 0x200 && state[9] == 0x400 && !accu_refresh_devices_busy();
}

static void seed(uintptr_t address, unsigned bytes, unsigned fill)
{
    memset((void *)(address - 16), fill, bytes + 32);
    data_cache_hit_writeback_invalidate((void *)(address - 16), bytes + 32);
}

static bool tagged(uint32_t raw, uintptr_t address)
{
    return (raw & 0xffffffc0u) == (((address & 0x1ffff000u) >> 4) | 0xc0);
}

static unsigned inspect_tags(struct row *r)
{
    const uintptr_t seed_base = r->state == RESIDENT ? OMS_TARGET : OMS_VICTIM;
    unsigned errors = 0;
    for (unsigned n = 0; n < r->records; ++n) {
        const unsigned active = footprint(r->form);
        for (unsigned line = 0; line < OMS_LINES; ++line) {
            if (!(active & (1u << line)))
                continue;
            const unsigned offset = n * OMS_RECORD_BYTES + line * 16;
            errors += !tagged(LIVE.pre[n][line], seed_base + offset);
            errors += !tagged(LIVE.post[n][line], OMS_TARGET + offset);
        }
    }
    r->pre_tags[0] = LIVE.pre[0][0];
    r->pre_tags[1] = LIVE.pre[r->records - 1][0];
    r->post_tags[0] = LIVE.post[0][0];
    r->post_tags[1] = LIVE.post[r->records - 1][0];
    return errors;
}

static unsigned inspect_payload(struct row *r)
{
    const unsigned bytes = r->records * OMS_RECORD_BYTES;
    const uint32_t old_victim = WORD_FILL(VICTIM_BYTE);
    const uint32_t new_victim = r->state == DIRTY ? OMS_DIRTY_VALUE : old_victim;
    const uint32_t old_target = WORD_FILL(TARGET_BYTE);
    unsigned errors = (r->sample.prime != old_target) + (r->drain_word != new_victim);
    for (unsigned i = 0; i < 2; ++i)
        errors += r->sample.old_victim[i] != old_victim || r->sample.new_victim[i] != new_victim ||
                  r->sample.old_target[i] != old_target;

    /* The ordered witness precedes this explicit target flush. The
       cached verification then checks all other words in every record. */
    data_cache_hit_writeback_invalidate((void *)OMS_TARGET, bytes);
    const volatile uint32_t *const target_guard = (void *)ACCU_SCRATCH(oms_target);
    const volatile uint32_t *const victim_guard = (void *)ACCU_SCRATCH(oms_victim);
    const volatile uint32_t *target = target_guard + 4;
    const volatile uint32_t *victim = victim_guard + 4;
    uint32_t expected_target[OMS_LINES * 4], expected_victim[OMS_LINES * 4];
    for (unsigned w = 0; w < OMS_LINES * 4; ++w) {
        expected_target[w] = old_target;
        const bool dirty_word = r->state == DIRTY && w % 4 == 3 && (footprint(r->form) & (1u << (w / 4)));
        expected_victim[w] = dirty_word ? OMS_DIRTY_VALUE : old_victim;
    }

    for (unsigned i = 0; i < sizeof stores / sizeof *stores; ++i) {
        const unsigned word = offset_at(r->form, i) / 4;
        const bool half = r->form == MIXED && stores[i].instruction == SH;
        expected_target[word] = half ? (OMS_STORE_VALUE & 0xffff0000u) | (old_target & 0xffffu) : OMS_STORE_VALUE;
    }
    r->target_words[0] = target[offset_at(r->form, 0) / 4];
    r->target_words[1] = target[(bytes - OMS_RECORD_BYTES + offset_at(r->form, 0)) / 4];
    for (unsigned w = 0; w < 4; ++w)
        errors += target_guard[w] != old_target || victim_guard[w] != old_victim ||
                  target[bytes / 4 + w] != old_target || victim[bytes / 4 + w] != old_victim;

    for (unsigned n = 0; n < r->records; ++n) {
        for (unsigned w = 0; w < OMS_LINES * 4; ++w)
            errors += target[w] != expected_target[w] || victim[w] != expected_victim[w];
        for (unsigned w = OMS_LINES * 4; w < OMS_RECORD_BYTES / 4; ++w)
            errors += target[w] != old_target || victim[w] != old_victim;
        target += OMS_RECORD_BYTES / 4;
        victim += OMS_RECORD_BYTES / 4;
    }
    return errors;
}

static unsigned inspect_time(struct row *r)
{
    const struct sample *const s = &r->sample;
    unsigned flags = 0;
    const uint32_t half = s->stamp[1] - s->stamp[0] - 1;
    if (!accu_count_phase_cycles(s->stamp, &r->cycles) ||
        (2 * (s->stamp[2] % 3) + half) % 6 != r->phase ||
        s->ordered - s->stamp[5] > 128 ||
        r->drain_close == s->ordered || r->drain_close - s->ordered > 256 ||
        s->last_close - s->last_open > 256 ||
        s->stamp[3] - s->last_close > 128)
        flags |= BAD_PHASE;

    if (s->beam[0] != OMS_LINE ||
        s->beam[1] - s->beam[0] > 12 || s->edge[1] - s->edge[0] > 128 ||
        s->stamp[2] - s->edge[1] < OMS_AGE || s->stamp[2] - s->edge[0] > OMS_AGE + 192)
        flags |= BAD_EDGE;
    if (!(s->ri[0] & 0x20000) || ((s->ri[0] ^ s->ri[1]) & ~0x10000u))
        flags |= BAD_DEVICE;
    return flags;
}

static bool measure(struct row *r)
{
    const unsigned bytes = r->records * OMS_RECORD_BYTES;
    seed(OMS_TARGET, bytes, TARGET_BYTE);
    seed(OMS_VICTIM, bytes, VICTIM_BYTE);
    LIVE.mask = footprint(r->form);
    LIVE.dirty = r->state == DIRTY;
    LIVE.phase = r->phase;
    LIVE.first_offset = offset_at(r->form, 0);
    LIVE.last_line = offset_at(r->form, sizeof stores / sizeof *stores - 1) & ~15u;

    const uintptr_t prepared = r->state == RESIDENT ? OMS_TARGET : OMS_VICTIM;
    if (((unsigned (*)(uintptr_t, uintptr_t, struct live *, unsigned))OMS_CODE)
        (OMS_TARGET, prepared, &LIVE, r->records))
        return false;
    r->sample = LIVE.sample;
    r->drain_close = LIVE.drain_close;
    r->drain_word = LIVE.drain_word;
    r->cycles = 0;
    r->flags = inspect_time(r);

    if (inspect_tags(r))
        r->flags |= BAD_TAG;
    r->errors = inspect_payload(r);
    if (r->errors)
        r->flags |= BAD_DATA;
    return true;
}

static void plan(struct row *r, bool full, unsigned cell)
{
    if (full) {
        r->form = cell / (LENGTHS * STATES);
        r->records = lengths[cell / STATES % LENGTHS];
        r->state = cell % STATES;
    } else {
        r->form = default_cells[cell].form;
        r->records = default_cells[cell].records;
        r->state = default_cells[cell].state;
    }
}

static void capture(struct accu_result *result)
{
    (void)result;
    PACKET.elapsed = TICKS_READ() - PACKET.elapsed;
    accu_probe_capture(ID, &PACKET, offsetof(struct packet, rows) + PACKET.complete * sizeof(struct row));
}

static bool same_opening(const struct row *a, const struct row *b)
{
    const uint32_t a_lo = a->sample.stamp[2] - a->sample.edge[1];
    const uint32_t a_hi = a->sample.stamp[2] - a->sample.edge[0];
    const uint32_t b_lo = b->sample.stamp[2] - b->sample.edge[1];
    const uint32_t b_hi = b->sample.stamp[2] - b->sample.edge[0];
    return a_lo <= b_hi && b_lo <= a_hi;
}

/* Remove the time through the first sample to isolate the tail. The timestamps
 * are Count ticks, so double their difference before subtracting it from the CPU
 * cycle total. */
static int32_t final_record_tail(const struct row *r)
{
    return (int32_t)r->cycles - 2 * (int32_t)(r->sample.first - r->sample.stamp[2]);
}

struct band { uint16_t lo, hi; };

static struct band demand_band(struct accu_result *result, const struct row *r)
{
    static const struct band band[MODES][LENGTHS][2] = {
        {{{456, 458}, {587, 588}}, {{3582, 3584}, {4682, 4683}}, {{7248, 7290}, {9390, 9440}}},
        {{{465, 512}, {640, 660}}, {{3876, 3912}, {5208, 5250}}, {{7840, 7920}, {10320, 10420}}},
    };
    const unsigned length = r->records == 1 ? 0 : r->records == 8 ? 1 : 2;
    if (r->mode == CLOSED && length < 2) {
        /* Warm repeats move the short clean and dirty totals by two and
         * one cycles respectively. Grade their service cuts separately. */
        static const struct band first[][2] = {
            {{25, 26}, {1587, 1589}}, {{25, 26}, {2072, 2073}},
        };
        const struct band prefix = first[r->state - CLEAN][length];
        const struct sample *const s = &r->sample;
        const unsigned last = r->state == DIRTY ? 35 : 19;
        accu_timing_check(result, s->first - s->stamp[2], prefix.lo, prefix.hi);
        accu_timing_check(result, s->last_close - s->last_open, last, last + 1);
    }

    if (r->mode == VISIBLE && r->state == DIRTY) {
        const struct sample *const s = &r->sample;
        const uint32_t last_access = s->last_close - s->last_open;
        const uint32_t first_of_last = s->first - s->stamp[2];
        if (r->records == 1) {
            /* Both cold boots reproduced a shorter approach to the
               last store paired with a longer last access. Verify
               both cuts before choosing its full-body band. */
            const bool long_last = last_access >= 42;
            accu_timing_check(result, s->last_open - s->stamp[2],
                              long_last ? 231 : 249, long_last ? 236 : 259);
            accu_timing_check(result, last_access, long_last ? 46 : 33, long_last ? 50 : 38);
            if (long_last)
                return (struct band){630, 640};
        } else if (r->records == 8) {
            /* A separate longer prefix appears even at intersecting
               beam brackets. Its last-record remainder is shorter. */
            const bool long_prefix = first_of_last >= 2340;
            accu_timing_check(result, first_of_last, long_prefix ? 2355 : 2278, long_prefix ? 2388 : 2310);
            accu_timing_check(result, s->stamp[3] - s->first,
                              long_prefix ? 258 : 305, long_prefix ? 280 : 342);
            if (long_prefix)
                return (struct band){5265, 5295};
        } else {
            /* The accumulated prefix can move at intersecting opening
               brackets, even when the final record's tail is steady. */
            accu_timing_check(result, first_of_last, 4880, 4932);
            accu_timing_check(result, final_record_tail(r), 550, 558);
        }
    }
    return band[r->mode][length][r->state - CLEAN];
}

static void score(struct accu_result *result)
{
    for (unsigned i = 0; i < PACKET.complete; ++i) {
        const struct row *const r = &PACKET.rows[i];
        if (r->state == RESIDENT) {
            const unsigned expected = OMS_WORDS * r->records + 2;
            accu_timing_check(result, r->cycles, expected, expected);
            continue;
        }

        const struct band cycles = demand_band(result, r);
        accu_timing_check(result, r->cycles, cycles.lo, cycles.hi);
        if (r->form == MIXED && r->state == DIRTY) {
            const unsigned partner = PACKET.full ? (r->visit ? i - LENGTHS * STATES : i + LENGTHS * STATES)
                                                : i + DEFAULT_CELLS / 2;
            const struct row *const word = &PACKET.rows[partner];
            if (!same_opening(r, word)) {
                PACKET.flags |= BAD_EDGE;
                accu_exact(result, PACKET.flags, 0);
                return;
            }
            if (r->mode == VISIBLE && r->records == OMS_MAX_RECORDS) {
                accu_timing_check(result, final_record_tail(r) - final_record_tail(word), -8, 8);
                continue;
            }
            const struct band other = demand_band(result, word);
            const bool same_band = cycles.lo == other.lo;
            const int32_t lo = same_band ? -24 : (int32_t)cycles.lo - other.hi;
            const int32_t hi = same_band ? 24 : (int32_t)cycles.hi - other.lo;
            accu_timing_check(result, (int32_t)r->cycles - (int32_t)word->cycles, lo, hi);
        }
    }
}

static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const bool full = accu_test_argument() == FULL_PROFILE;
    const unsigned visits = full ? VISITS : 1;
    const unsigned cells = full ? CELLS : DEFAULT_CELLS;

    const uint32_t start = TICKS_READ();
    memset(&PACKET, 0, offsetof(struct packet, rows));
    PACKET.magic = MAGIC;
    PACKET.version = 3;
    PACKET.stride = sizeof(struct row);
    PACKET.elapsed = start;
    PACKET.code = OMS_CODE;
    PACKET.body = OMS_CODE + OMS_BODY;
    PACKET.target = OMS_TARGET;
    PACKET.victim = OMS_VICTIM;
    PACKET.screen = PhysicalAddr(ACCU_SCRATCH(fill_geometry_far));
    PACKET.record_bytes = OMS_RECORD_BYTES;
    PACKET.body_slots = OMS_WORDS;
    PACKET.full = full;

    C0_WRITE_STATUS((C0_STATUS() | 0x20000000u) & ~1u);
    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);
    accu_after_cleanup(capture);
    memset(ACCU_SCRATCH(fill_geometry_far), SCREEN_BYTE, ACCU_fill_geometry_far_BYTES);
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(fill_geometry_far), ACCU_fill_geometry_far_BYTES);
    if (!prepare_video(PACKET.screen)) {
        PACKET.flags = BAD_DEVICE;
        goto finish;
    }
    accu_install_code((void *)OMS_CODE, oms_image, OMS_CODE_BYTES);

    unsigned previous_form = FORMS;
    for (unsigned visit = 0; visit < visits; ++visit) {
        for (unsigned pass = 0; pass < MODES; ++pass) {
            const unsigned mode = pass ^ visit;
            const unsigned h = mode == VISIBLE ? H_OPEN : 0;
            if ((vi[9] != h && !accu_vi_start_scanout(CONTROL, h, V_PASS)) || !mode_snapshot(mode, PACKET.screen)) {
                PACKET.flags |= BAD_DEVICE;
                goto finish;
            }
            for (unsigned i = 0; i < cells; ++i) {
                const unsigned cell = visit ? cells - 1 - i : i;
                struct row row;
                row.visit = visit;
                row.mode = mode;
                plan(&row, full, cell);
                row.phase = 3 * visit;
                if (previous_form != row.form) {
                    install(row.form);
                    previous_form = row.form;
                }
                if (!measure(&row)) {
                    PACKET.flags |= BAD_EDGE;
                    goto finish;
                }
                PACKET.flags |= row.flags;
                PACKET.rows[PACKET.complete++] = row;
            }
        }
    }

    if (accu_refresh_devices_busy())
        PACKET.flags |= BAD_DEVICE;
    const volatile uint32_t *const pixels = UncachedAddr(ACCU_SCRATCH(fill_geometry_far));
    for (unsigned y = 0; y < 240; ++y)
        if (pixels[160 * y] != WORD_FILL(SCREEN_BYTE) || pixels[160 * y + 159] != WORD_FILL(SCREEN_BYTE))
            PACKET.flags |= BAD_DATA;
finish:
    accu_exact(result, PACKET.flags, 0);
    if (!PACKET.flags)
        score(result);
}

static const struct accu_parameter_range ranges[] = {
    {FULL_PROFILE, FULL_PROFILE, 1, "Full reciprocal store matrix"},
};
static const struct accu_parameters parameters = {
    .ranges = ranges, .range_count = sizeof ranges / sizeof *ranges,
};
const struct accu_test_meta accu_meta_2430 = {.parameters = &parameters};

ACCU_TEST_TABLE(accu_object_reset_store_tests) = {
    {ID, "cpu.object-reset-mixed-stores (CPU clocks)", test,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2430},
    {0},
};
