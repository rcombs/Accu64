#include "clean_sw_return_layout.h"
#include "count_phase.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"
#include "refresh.h"
#include "scratch_code.h"

#include <libdragon.h>

enum {
    ID = 2419, MAGIC = 0x43535731, /* CSW1 */
    GAPS = 7, FOUR_WORDS = GAPS, SINGLE = GAPS + 1, FORMS = GAPS + 2,
    PHASES = 6, STATES = 2, VISITS = 2, CELLS = FORMS * PHASES * STATES,
    BAD_SETUP = 1, BAD_TAG = 2, BAD_BACKING = 4, BAD_PHASE = 8,
    BAD_EDGE = 16, BAD_DEVICE = 32,
};

struct live {
    uint32_t pre[CSW_LINES], post[CSW_LINES], i_pre[CSW_I_LINES], i_post[CSW_I_LINES];
    uint32_t stamp[6], ordered, edge[2], beam[2], ri[2], prime, control, cold, saved_tag[2];
    uint64_t saved_regs[8];
};

struct row {
    uint32_t visit, form, phase, cold, flags, cycles;
    uint32_t stamp[6], ordered, edge[2], beam[2], ri[2], prime, control;
    uint32_t d_first[2], d_last[2], before_hash, after_hash;
};

struct packet {
    uint32_t magic, version, stride, complete, flags, elapsed;
    uint32_t code, body, demand, alias, prime, lines, phase_count, visits;
    uint32_t control, h_start, v_start, h_sync, v_sync, leap, busy[2];
    uint32_t phase_origin;
    struct row rows[VISITS * CELLS];
};

enum {
    ACCU_clean_sw_code_OFFSET = ACCU_cop1_zero_code_OFFSET, ACCU_clean_sw_code_BYTES = CSW_CODE_BYTES,
    ACCU_clean_sw_live_OFFSET = ACCU_cop1_zero_live_OFFSET, ACCU_clean_sw_live_BYTES = CSW_LIVE_BYTES,
    LINE_WORDS = CSW_LINE_BYTES / 4,
    DATA_WORDS = CSW_LINES * LINE_WORDS,
    D_INDEX = 0x1fff,
};
#define LIVE (*(struct live *)ACCU_SCRATCH(clean_sw_live))
#define PACKET (*(struct packet *)ACCU_SCRATCH(probe_packet))
ACCU_SCRATCH_CHECK(clean_sw_code, CSW_CODE_BYTES, 32);
ACCU_SCRATCH_CHECK(clean_sw_live, sizeof LIVE, 16);
ACCU_SCRATCH_BEFORE(clean_sw_code, clean_sw_live);
ACCU_SCRATCH_BEFORE(clean_sw_live, cop1_cache_window);
_Static_assert(CSW_CODE == ACCU_SCRATCH_BASE + ACCU_clean_sw_code_OFFSET &&
               CSW_LIVE == ACCU_SCRATCH_BASE + ACCU_clean_sw_live_OFFSET &&
               CSW_DEMAND - CSW_LINE_BYTES >= ACCU_SCRATCH_BASE + ACCU_cop1_cache_window_OFFSET &&
               CSW_DEMAND + CSW_ALIAS + CSW_PRIME + CSW_LINE_BYTES <=
                   ACCU_SCRATCH_BASE + ACCU_cop1_cache_window_OFFSET + ACCU_cop1_cache_window_BYTES &&
               !(CSW_DEMAND & (CSW_LINE_BYTES - 1)) && !(CSW_ALIAS & D_INDEX) &&
               CSW_PRIME >= (CSW_LINES + 1) * CSW_LINE_BYTES &&
               !((CSW_DEMAND ^ (CSW_DEMAND + CSW_PRIME)) & ~0x7ffu) &&
               (CSW_LIVE & D_INDEX) >= ((CSW_DEMAND + CSW_PRIME) & D_INDEX) + CSW_LINE_BYTES,
               "Store train, clean alias, prime and live state placement");
_Static_assert(offsetof(struct live, post) == CSW_POST && offsetof(struct live, i_pre) == CSW_IPRE &&
               offsetof(struct live, i_post) == CSW_IPOST && offsetof(struct live, stamp) == CSW_STAMP &&
               offsetof(struct live, cold) == CSW_COLD && offsetof(struct live, saved_regs) == CSW_SAVED_REGS &&
               sizeof PACKET <= ACCU_probe_packet_BYTES && sizeof(struct row) == 108 &&
               offsetof(struct packet, rows) == 92, "Store phase layout");

extern const uint32_t csw_image[], csw_close[], csw_end[];
static volatile const uint32_t *const vi = (void *)0xa4400000u;

static unsigned lines(unsigned form)
{
    return form == SINGLE ? 1 : CSW_LINES;
}

static unsigned stores_per_line(unsigned form)
{
    return form == FOUR_WORDS ? LINE_WORDS : 1;
}

static uint32_t seed(int word)
{
    return 0x579a132bu + (uint32_t)word * 0x2731du;
}

static void seed_data(void)
{
    volatile uint32_t *const target = UncachedAddr((void *)CSW_DEMAND);
    volatile uint32_t *const alias = UncachedAddr((void *)(CSW_DEMAND + CSW_ALIAS));
    const unsigned bytes = (DATA_WORDS + 2 * LINE_WORDS) * sizeof *target;
    data_cache_hit_writeback_invalidate((void *)(CSW_DEMAND - CSW_LINE_BYTES), bytes);
    data_cache_hit_writeback_invalidate((void *)(CSW_DEMAND + CSW_ALIAS - CSW_LINE_BYTES), bytes);
    for (int i = -LINE_WORDS; i < DATA_WORDS + LINE_WORDS; ++i) {
        target[i] = seed(i);
        alias[i] = ~seed(i);
    }
    target[CSW_PRIME / 4] = CSW_PRIME_WORD;
    __asm__ volatile("sync" ::: "memory");
}

static void install(unsigned form)
{
    volatile uint32_t *slot = UncachedAddr((void *)(CSW_CODE + CSW_BODY));
    const unsigned stores = stores_per_line(form);
    const unsigned nop_slots = form < GAPS ? form : 0;
    /* VR4300 User's Manual, §4.6.6–7. A following data access can
       stall for the store's WB stage. Register-only gaps leave DC free. */
    for (unsigned line = 0; line < lines(form); ++line) {
        for (unsigned word = 0; word < stores; ++word)
            *slot++ = 0xac800000u | (line * CSW_LINE_BYTES + word * 4); /* SW zero,offset(a0) */
        for (unsigned i = 0; i < nop_slots; ++i)
            *slot++ = 0;
    }
    for (const uint32_t *op = csw_close; op != csw_end; ++op)
        *slot++ = *op;
    __asm__ volatile("sync" ::: "memory");
    inst_cache_hit_invalidate((void *)(CSW_CODE + CSW_BODY), CSW_CODE_BYTES - CSW_BODY);
}

static bool tagged(uint32_t raw, uintptr_t address, uint32_t valid)
{
    return (raw & 0x0fffffc0u) == (((address & 0x1ffff000u) >> 4) | valid);
}

static unsigned inspect(struct row *r, uint32_t phase_origin)
{
    unsigned flags = 0;
    const unsigned count = lines(r->form);
    for (unsigned i = 0; i < CSW_LINES; ++i) {
        const uintptr_t target = CSW_DEMAND + i * CSW_LINE_BYTES;
        const uintptr_t incoming = target + (r->cold ? CSW_ALIAS : 0);
        /* Index Load Tag reads PState 11 for both clean and dirty
           valid D-cache lines (VR4300 User's Manual, Figure 5-18).
           The load-only seed establishes a clean starting state. */
        if (!tagged(LIVE.pre[i], incoming, 0xc0) ||
            !tagged(LIVE.post[i], i < count ? target : incoming, 0xc0))
            flags |= BAD_TAG;
    }
    for (unsigned i = 0; i < CSW_I_LINES; ++i) {
        const uintptr_t code = CSW_CODE + (CSW_OPEN & -32) + i * 32;
        if (!tagged(LIVE.i_pre[i], code, 0x80) || !tagged(LIVE.i_post[i], code, 0x80))
            flags |= BAD_TAG;
    }

    volatile uint32_t *const target = UncachedAddr((void *)CSW_DEMAND);
    const volatile uint32_t *const alias = UncachedAddr((void *)(CSW_DEMAND + CSW_ALIAS));
    r->before_hash = 2166136261u;
    r->after_hash = 2166136261u;
    for (int i = -LINE_WORDS; i < DATA_WORDS + LINE_WORDS; ++i) {
        const uint32_t old = target[i];
        if (old != seed(i) || alias[i] != ~seed(i))
            flags |= BAD_BACKING;
        r->before_hash = (r->before_hash ^ old) * 16777619u;
    }
    data_cache_hit_writeback_invalidate((void *)CSW_DEMAND, DATA_WORDS * sizeof *target);
    data_cache_hit_writeback_invalidate((void *)(CSW_DEMAND + CSW_ALIAS), DATA_WORDS * sizeof *alias);
    for (int i = -LINE_WORDS; i < DATA_WORDS + LINE_WORDS; ++i) {
        const bool written = i >= 0 && (unsigned)i < count * LINE_WORDS &&
                             (unsigned)i % LINE_WORDS < stores_per_line(r->form);
        const uint32_t value = target[i];
        if (value != (written ? 0 : seed(i)) || alias[i] != ~seed(i))
            flags |= BAD_BACKING;
        r->after_hash = (r->after_hash ^ value) * 16777619u;
        if (written)
            target[i] = seed(i);
    }
    __asm__ volatile("sync" ::: "memory");
    if (LIVE.prime != CSW_PRIME_WORD)
        flags |= BAD_BACKING;

    const uint32_t half = LIVE.stamp[1] - LIVE.stamp[0] - 1;
    const unsigned phase = accu_count_phase_unwrap(2 * (LIVE.stamp[2] % 3) + half,
                                                   LIVE.stamp[2], phase_origin);
    if (!accu_count_phase_cycles(LIVE.stamp, &r->cycles) ||
        phase % PHASES != r->phase ||
        LIVE.ordered - LIVE.stamp[5] > 64)
        flags |= BAD_PHASE;
    if (LIVE.beam[0] >= 525 || LIVE.control ||
        LIVE.edge[1] - LIVE.edge[0] > 128 || LIVE.stamp[2] - LIVE.edge[1] < CSW_AGE ||
        LIVE.stamp[2] - LIVE.edge[0] > CSW_AGE + 192 ||
        LIVE.stamp[5] - LIVE.edge[0] > CSW_LAST_AGE)
        flags |= BAD_EDGE;
    if (!(LIVE.ri[0] & 0x20000u) || ((LIVE.ri[0] ^ LIVE.ri[1]) & ~0x10000u))
        flags |= BAD_DEVICE;
    return flags;
}

static void capture(struct accu_result *result)
{
    (void)result;
    PACKET.elapsed = TICKS_READ() - PACKET.elapsed;
    accu_probe_capture(ID, &PACKET, offsetof(struct packet, rows) + PACKET.complete * sizeof(struct row));
}

static unsigned warm_cycles(unsigned form)
{
    /* §4.6.7 predicts a one-cycle WB interlock between consecutive
       cache accesses. The Count bracket also includes one fixed NOP. */
    if (form == SINGLE)
        return 3;
    if (form == FOUR_WORDS)
        return 2 * DATA_WORDS + 1;
    if (!form)
        return 2 * CSW_LINES + 1;
    return CSW_LINES * (1 + form) + 2;
}

static int32_t miss_cycles(unsigned visit, unsigned phase, unsigned form)
{
    const unsigned cell = (form * PHASES + phase) * STATES + 1;
    return PACKET.rows[visit * CELLS + (visit ? CELLS - 1 - cell : cell)].cycles;
}

static void score(struct accu_result *result)
{
    /* Cold SC64 bands span every opening phase. See the CSW1
       qualification for the recurring slope and the isolated return. */
    static const struct { int16_t min, max; } miss[FORMS] = {
        {1249, 1250}, {1250, 1251}, {1297, 1298}, {1344, 1346},
        {1346, 1347}, {1393, 1394}, {1440, 1442}, {1441, 1442}, {40, 41},
    };
    for (unsigned i = 0; i < PACKET.complete; ++i) {
        const struct row *const r = &PACKET.rows[i];
        if (r->cold) {
            accu_timing_check(result, r->cycles, miss[r->form].min, miss[r->form].max);
        } else {
            const unsigned expected = warm_cycles(r->form);
            accu_timing_check(result, r->cycles, expected, expected);
        }
    }
    for (unsigned visit = 0; visit < VISITS; ++visit) {
        for (unsigned phase = 0; phase < PHASES; ++phase) {
            const int32_t gap_1 = miss_cycles(visit, phase, 1);
            accu_timing_check(result, gap_1 - miss_cycles(visit, phase, 0), 1, 1);
            for (unsigned gap = 1; gap <= 3; ++gap) {
                const int32_t change = miss_cycles(visit, phase, gap + 3) - miss_cycles(visit, phase, gap);
                accu_timing_check(result, change, 3 * CSW_LINES, 3 * CSW_LINES);
            }
            const int32_t four_vs_three = miss_cycles(visit, phase, FOUR_WORDS) - miss_cycles(visit, phase, 3);
            accu_timing_check(result, four_vs_three, 96, 97);
        }
    }
}

static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }

    const uint32_t start = TICKS_READ();
    memset(&PACKET, 0, offsetof(struct packet, rows));
    PACKET.magic = MAGIC;
    PACKET.version = 2;
    PACKET.stride = sizeof(struct row);
    PACKET.elapsed = start;
    PACKET.phase_origin = start;
    PACKET.code = CSW_CODE;
    PACKET.body = CSW_CODE + CSW_BODY;
    PACKET.demand = CSW_DEMAND;
    PACKET.alias = CSW_DEMAND + CSW_ALIAS;
    PACKET.prime = CSW_DEMAND + CSW_PRIME;
    PACKET.lines = CSW_LINES;
    PACKET.phase_count = PHASES;
    PACKET.visits = VISITS;

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);
    accu_after_cleanup(capture);
    const bool quiet = accu_probe_quiet_ntsc_video();
    PACKET.control = vi[0];
    PACKET.h_start = vi[9];
    PACKET.v_start = vi[10];
    PACKET.h_sync = vi[7];
    PACKET.v_sync = vi[6];
    PACKET.leap = vi[8];
    PACKET.busy[0] = accu_refresh_devices_busy();
    if (!quiet || PACKET.control || PACKET.h_start || PACKET.v_start != 0x03ff0000 ||
        PACKET.h_sync != 3093 || PACKET.v_sync != 525 || PACKET.busy[0]) {
        PACKET.flags = BAD_SETUP;
    } else {
        accu_install_code((void *)CSW_CODE, csw_image, CSW_CODE_BYTES);
        seed_data();
        unsigned previous = FORMS;
        for (unsigned visit = 0; visit < VISITS; ++visit) {
            for (unsigned i = 0; i < CELLS; ++i) {
                const unsigned cell = visit ? CELLS - 1 - i : i;
                /* The retained packet spans D-cache indices under test.
                   Keep its next write after backing and flush verification. */
                struct row sample;
                struct row *const r = &sample;
                r->visit = visit;
                r->cold = cell % STATES;
                r->phase = cell / STATES % PHASES;
                r->form = cell / (PHASES * STATES);
                r->cycles = 0;
                if (previous != r->form) {
                    install(r->form);
                    previous = r->form;
                }
                LIVE.cold = r->cold;
                ((void (*)(const uint32_t *, struct live *, unsigned, unsigned))CSW_CODE)
                    ((void *)CSW_DEMAND, &LIVE, start, accu_count_phase_relative(r->phase, start));
                r->flags = inspect(r, start);
                PACKET.flags |= r->flags;
                memcpy(r->stamp, LIVE.stamp, sizeof r->stamp);
                memcpy(r->edge, LIVE.edge, sizeof r->edge);
                memcpy(r->beam, LIVE.beam, sizeof r->beam);
                memcpy(r->ri, LIVE.ri, sizeof r->ri);
                r->ordered = LIVE.ordered;
                r->prime = LIVE.prime;
                r->control = LIVE.control;
                r->d_first[0] = LIVE.pre[0];
                r->d_first[1] = LIVE.post[0];
                const unsigned last = lines(r->form) - 1;
                r->d_last[0] = LIVE.pre[last];
                r->d_last[1] = LIVE.post[last];
                PACKET.rows[PACKET.complete++] = sample;
            }
        }
        PACKET.busy[1] = accu_refresh_devices_busy();
        if (PACKET.busy[1])
            PACKET.flags |= BAD_DEVICE;
    }
    accu_exact(result, PACKET.flags, 0);
    if (!PACKET.flags)
        score(result);
}

ACCU_TEST_TABLE(accu_clean_sw_return_tests) = {
    {ID, "cpu.clean-sw-return-phase (CPU clocks)", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {0},
};
