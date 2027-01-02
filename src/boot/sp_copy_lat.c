#include "accu64.h"
#include "cpu/count_phase.h"
#include "fault.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"
#include "refresh.h"
#include "report.h"
#include "scratch_code.h"
#include "sp_copy_lat_layout.h"
#include "test_policy.h"

#include <rdk.h>
#include <stddef.h>

enum {
    ID = 4153, MAGIC = 0x53434c31, /* SCL1 */
    SHORT_WORDS = 504, LONG_WORDS = 1008, LAT_A = 0x40, LAT_B = 0x50,
    PORTABLE_WORDS = 4, PORTABLE_PLUS = PORTABLE_WORDS + 1, PORTABLE_COHORT = 4,
    PORTABLE_FORWARD = 3, PORTABLE_REVERSE = 4, SHORT_BANK_LIMIT = 2048,
    UNGRADED = 0, SC64_TIMING = 1, PORTABLE_TIMING = 2,
    PHASES = 6, ORDERS = 2, LENGTHS = 2, TAPS = 2, LATS = 2,
    MAX_ROWS = PHASES * ORDERS * LENGTHS * TAPS * LATS,
    COHORT = LENGTHS * TAPS * LATS,
    BANK = 0x10000, REFRESH = 0x20000, GUARD = 0xb529df41,
    SP_BASE = 0xa4000000u, CART_BASE = 0xb0001040u,
    BAD_SETUP = 1, BAD_PI = 2, BAD_PHASE = 4, BAD_COPY = 8, BAD_TIME = 16,
};

struct scl_trace {
    uint32_t count[6], first, exit, drain, local_end, cart_end, edge[2], ri[2], done;
    uint32_t end_ri, end_stamp;
};

struct scl_row {
    uint32_t order, phase, words, tap, lat, flags, clocks;
    uint32_t observed[4], pi_before, pi_after, ri_after;
    uint32_t sp_before, sp_after, payload_errors, guard_errors;
    struct scl_trace trace;
};

struct scl_packet {
    uint32_t magic, version, profile, expected, count, flags, origin, stride;
    uint32_t before[4], after[4];
    struct accu_cart_identity cart;
    uint32_t qualified;
    struct scl_row rows[MAX_ROWS];
};

static const volatile uint32_t *const cart = (void *)CART_BASE;
static volatile uint32_t *const ram = (void *)SP_BASE;
static volatile uint32_t *const dom1 = (void *)0xa4600014u;
static const volatile uint32_t *const refresh = (void *)0xa4700010u;
static uint32_t saved_lat, expected[LONG_WORDS];
extern const uint32_t scl_image[], scl_end[];
extern const uint32_t scl_entry[], scl_short_entry[];
extern const uint32_t bfh_start[], bfh_start_end[], bfh_limit[], bfh_worker[], bfh_worker_end[];
extern const uint32_t bfh_exit[], bfh_exit_end[], bfh_tap[];

_Static_assert(offsetof(struct scl_trace, first) == SCL_FIRST &&
               offsetof(struct scl_trace, done) == SCL_DONE &&
               offsetof(struct scl_trace, end_stamp) == SCL_END_STAMP &&
               sizeof(struct scl_row) == 144 && offsetof(struct scl_packet, rows) == 88 &&
               sizeof(struct scl_packet) <= ACCU_probe_packet_BYTES, "SCL1 trace layout");
_Static_assert(0x40 + LONG_WORDS * 4 == 0x1000, "Long copy ends at the DMEM boundary");
_Static_assert(0x40 + PORTABLE_PLUS * 4 < SCL_PORTABLE_ENTRY, "Short copies leave the entry stub untouched");

static bool portable_profile(unsigned profile)
{
    return profile == PORTABLE_FORWARD || profile == PORTABLE_REVERSE;
}

static unsigned timing_contract(const struct scl_packet *p)
{
    if (p->before[1] != 0x12 || p->before[2] != 7 || p->before[3] != 3)
        return UNGRADED;
    if (portable_profile(p->profile))
        return p->before[0] == LAT_A ? PORTABLE_TIMING : UNGRADED;
    return p->cart.signature == 0x53437632u && p->cart.firmware_version == 0x00020014u &&
           p->cart.firmware_revision == 2 ? SC64_TIMING : UNGRADED;
}

static void domain(uint32_t words[4])
{
    for (unsigned i = 0; i < 4; ++i)
        words[i] = dom1[i];
}

static void restore(void)
{
    const uint32_t start = TICKS_READ();
    while ((*PI_STATUS & 3) && TICKS_READ() - start < TICKS_FROM_MS(4)) {}
    if (!(*PI_STATUS & 3)) {
        dom1[0] = saved_lat;
        (void)dom1[0];
    }
    accu_probe_restore_rdp_sp_video();
}

static uint32_t short_entry_word(unsigned words, unsigned i)
{
    /* Reuse the BFH setup of both addresses, JR, and its limit slot.
       The short launcher enters this stub beyond the guarded copy. */
    return i == 3 ? (*bfh_limit & 0xffff0000u) | words * 4 : bfh_start[bfh_limit - bfh_start - 3 + i];
}

static void setup_copy(unsigned words, bool tap, bool short_window)
{
    /* Cartridge contents are inert. Every destination starts distinct
       from the expected data, including words occupied by the loader. */
    for (unsigned i = 0; i < LONG_WORDS; ++i)
        ram[16 + i] = ~expected[i];
    if (short_window) {
        for (unsigned i = 0; i < bfh_worker_end - bfh_worker; ++i)
            ram[i] = bfh_worker[i];
        for (unsigned i = 0; i < bfh_exit_end - bfh_exit; ++i)
            ram[0x28 / 4 + i] = bfh_exit[i];
        ram[0x3c / 4] = GUARD;
        ram[16 + PORTABLE_PLUS] = GUARD;
        for (unsigned i = 0; i < 4; ++i)
            ram[SCL_PORTABLE_ENTRY / 4 + i] = short_entry_word(words, i);
        __asm__ volatile("sync" ::: "memory");
        return;
    }
    for (unsigned i = 0; i < bfh_start_end - bfh_start; ++i)
        ram[16 + i] = bfh_start[i];
    const uint32_t limit = *bfh_limit & 0xffff0000u;
    ram[16 + (bfh_limit - bfh_start)] = limit | words * 4;
    for (unsigned i = 0; i < bfh_worker_end - bfh_worker; ++i)
        ram[0x64 / 4 + i] = bfh_worker[i];
    for (unsigned i = 0; i < bfh_exit_end - bfh_exit; ++i)
        ram[0x28 / 4 + i] = bfh_exit[i];
    ram[0x3c / 4] = tap ? *bfh_tap : 0;
    ram[16 + words] = GUARD;
    __asm__ volatile("sync" ::: "memory");
}

static unsigned grade_row(struct scl_row *r, const struct scl_packet *p)
{
    unsigned flags = 0;
    const struct scl_trace *const t = &r->trace;
    const uint32_t elapsed = t->count[3] - t->count[2];
    if (!t->done || !accu_count_phase_cycles(t->count, &r->clocks) ||
        accu_count_phase_elapsed(t->count[2], p->origin, t->count[1] - t->count[0] - 1) != r->phase ||
        (t->ri[0] ^ t->ri[1]) != BANK || (t->ri[1] & (BANK | REFRESH)) != (BANK | REFRESH) ||
        ((t->ri[1] ^ r->ri_after) & ~BANK) || t->edge[1] - t->edge[0] > 96 ||
        t->count[2] - t->edge[1] < SCL_LEAD || t->count[2] - t->edge[1] > SCL_LEAD + 96 ||
        t->exit - t->count[2] > t->drain - t->count[2] || t->drain - t->count[2] > elapsed ||
        (r->tap ? t->first - t->count[2] > t->exit - t->count[2] : t->first != 0))
        flags |= BAD_PHASE;
    if (portable_profile(p->profile) &&
        (t->end_ri != t->ri[1] || t->end_stamp - t->edge[0] >= SHORT_BANK_LIMIT ||
         t->end_stamp - t->count[5] >= SHORT_BANK_LIMIT))
        flags |= BAD_PHASE;
    if (r->payload_errors || r->guard_errors || t->local_end != SP_BASE + 4 * r->words ||
        t->cart_end != CART_BASE - 0x1040 + 4 * r->words ||
        (r->sp_before & 13) != 1 || r->sp_after != r->sp_before)
        flags |= BAD_COPY;
    if (r->observed[0] != r->lat || ((r->pi_before | r->pi_after) & 15))
        flags |= BAD_PI;
    for (unsigned i = 1; i < 4; ++i)
        if (r->observed[i] != p->before[i])
            flags |= BAD_PI;
    return flags;
}

static unsigned measure(struct scl_row *r, const struct scl_packet *p, void *code)
{
    const bool short_window = portable_profile(p->profile);
    setup_copy(r->words, r->tap, short_window);
    uint32_t prefix[16];
    const unsigned worker_words = bfh_worker_end - bfh_worker;
    for (unsigned i = 0; i < 16; ++i)
        prefix[i] = i < worker_words ? bfh_worker[i] : ram[i];
    r->sp_before = *SP_STATUS;
    r->pi_before = *PI_STATUS;
    if (r->pi_before & 15)
        return BAD_PI;
    /* This caller and the sampler are in RDRAM. Drain and read back
       the write before sampling BANK, and restore before reading ROM. */
    dom1[0] = r->lat;
    domain(r->observed);
    if (r->observed[0] == r->lat && !(*PI_STATUS & 15))
        ((void (*)(struct scl_trace *, void *, uint32_t, unsigned))code)(&r->trace, code, p->origin, r->phase);
    r->pi_after = *PI_STATUS;
    if (r->pi_after & 3)
        return BAD_PI;
    dom1[0] = saved_lat;
    if (dom1[0] != saved_lat)
        return BAD_PI;
    r->ri_after = *refresh;
    r->sp_after = *SP_STATUS;
    for (unsigned i = 0; i < r->words; ++i)
        r->payload_errors += ram[16 + i] != expected[i];
    for (unsigned i = 0; i < 16; ++i)
        r->guard_errors += ram[i] != prefix[i];
    if (!short_window)
        r->guard_errors += ram[16 + r->words] != GUARD;
    for (unsigned i = r->words + !short_window; i < LONG_WORDS; ++i) {
        const unsigned address = 16 + i;
        const unsigned stub = SCL_PORTABLE_ENTRY / 4;
        uint32_t word = ~expected[i];
        if (short_window && i == PORTABLE_PLUS)
            word = GUARD;
        if (short_window && address >= stub && address < stub + 4)
            word = short_entry_word(r->words, address - stub);
        r->guard_errors += ram[address] != word;
    }
    return grade_row(r, p);
}

static bool matched(const struct scl_row *cohort, unsigned count)
{
    uint32_t latest = 0, earliest = UINT32_MAX;
    for (unsigned i = 0; i < count; ++i) {
        const struct scl_trace *const t = &cohort[i].trace;
        const uint32_t low = t->count[2] - t->edge[1], high = t->count[2] - t->edge[0];
        if (low > latest)
            latest = low;
        if (high < earliest)
            earliest = high;
    }
    return latest <= earliest;
}

static unsigned grade_time(int observed, int target)
{
    /* Programming Manual §27.1 gives the PI timing fields. The
       measured turn is about 366/390 CPU clocks at LAT 0x40/0x50.
       Allow a full 512-clock turn aperture per two-run contrast for
       opening, page and drain phase. The four-run contrast combines
       two apertures. This grades throughput at copy scale. */
    return accu_timing_in_range(observed, target - 512, target + 512) ? 0 : BAD_TIME;
}

static void grade_cohort(struct scl_packet *p, struct scl_row cohort[COHORT])
{
    if (!matched(cohort, COHORT)) {
        cohort[0].flags |= BAD_PHASE;
        p->flags |= BAD_PHASE;
        return;
    }
    if (p->qualified != SC64_TIMING)
        return;
    const bool reverse = cohort[0].order != 0;
    for (unsigned tap = 0; tap < TAPS; ++tap) {
        /* The reverse pass stores long B/A before short B/A. */
        const unsigned offset = tap * LATS;
        struct scl_row *const short_a = &cohort[reverse ? COHORT - 1 - offset : offset];
        struct scl_row *const short_b = short_a + (reverse ? -1 : 1);
        const int group = (int)(TAPS * LATS);
        struct scl_row *const long_a = short_a + (reverse ? -group : group);
        struct scl_row *const long_b = long_a + (reverse ? -1 : 1);
        const int short_lat = (int)short_b->clocks - (int)short_a->clocks;
        const int long_lat = (int)long_b->clocks - (int)long_a->clocks;
        const int low_length = (int)long_a->clocks - (int)short_a->clocks;
        const int high_length = (int)long_b->clocks - (int)short_b->clocks;
        const int slope = long_lat - short_lat;
        const int expected_slope = 24 * (LONG_WORDS - SHORT_WORDS);
        short_b->flags |= grade_time(short_lat, 24 * SHORT_WORDS);
        long_a->flags |= grade_time(low_length, 366 * (LONG_WORDS - SHORT_WORDS));
        long_b->flags |= grade_time(long_lat, 24 * LONG_WORDS) |
                         grade_time(high_length, 390 * (LONG_WORDS - SHORT_WORDS));
        if (!accu_timing_in_range(slope, expected_slope - 1024, expected_slope + 1024))
            long_b->flags |= BAD_TIME;
        p->flags |= short_b->flags | long_a->flags | long_b->flags;
    }
}

static void grade_portable(struct accu_result *result, struct scl_packet *p)
{
    for (unsigned i = 0; i < p->count; i += PORTABLE_COHORT)
        if (!matched(&p->rows[i], PORTABLE_COHORT)) {
            p->rows[i].flags |= BAD_PHASE;
            p->flags |= BAD_PHASE;
        }
    accu_exact(result, p->flags, 0);
    if (p->flags)
        return;
    for (unsigned i = 0; i < p->count; i += PORTABLE_COHORT) {
        struct scl_row *const cohort = &p->rows[i];
        const bool reverse = cohort[0].order != 0;
        const unsigned last = PORTABLE_COHORT - 1;
        const int sa = (int)cohort[reverse ? last : 0].clocks;
        const int sb = (int)cohort[reverse ? last - 1 : 1].clocks;
        const int la = (int)cohort[reverse ? last - 2 : 2].clocks;
        const int lb = (int)cohort[reverse ? 0 : last].clocks;
        /* Same-cart comparisons in the demonstrated quiet aperture.
           Score the components too, so common errors in both length
           steps cannot cancel in the 24-clock difference. */
        const int observed[] = {(lb - la) - (sb - sa), la - sa, lb - sb, sb - sa, lb - la};
        static const int targets[] = {24, 366, 390, 96, 120};
        for (unsigned j = 0; j < sizeof targets / sizeof *targets; ++j) {
            accu_timing_check(result, observed[j], targets[j], targets[j]);
            if (observed[j] != targets[j]) {
                cohort[0].flags |= BAD_TIME;
                p->flags |= BAD_TIME;
            }
        }
    }
}

static void sp_copy_lat(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    struct scl_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    *p = (struct scl_packet){.magic = MAGIC, .version = 3,
                            .profile = accu_test_argument(), .stride = sizeof p->rows[0]};
    const bool short_window = portable_profile(p->profile);
    const unsigned cohort = short_window ? PORTABLE_COHORT : COHORT;
    const unsigned phases = p->profile ? PHASES : 1;
    p->expected = phases * ORDERS * cohort;
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    domain(p->before);
    saved_lat = p->before[0];
    if (saved_lat > LAT_A) {
        accu_skip(result, ACCU_SKIP_BOOT_DEVICE_STATE);
        return;
    }
    accu_on_cleanup(restore);
    p->cart = *accu_boot_cart_identity();
    p->qualified = timing_contract(p);
    if (short_window && !p->qualified) {
        domain(p->after);
        accu_skip(result, ACCU_SKIP_BOOT_DEVICE_STATE);
        accu_probe_capture(ID, p, offsetof(struct scl_packet, rows));
        return;
    }
    void *const code = ACCU_SCRATCH(dcr_code);
    const size_t bytes = (scl_end - scl_image) * sizeof scl_image[0];
    if (!accu_guard_rcp_origin(&p->origin) || !accu_probe_quiet_ntsc_video() ||
        accu_refresh_devices_busy() || bytes > ACCU_dcr_code_BYTES ||
        !(*refresh & REFRESH) || (*PI_STATUS & 15)) {
        p->flags = BAD_SETUP;
        goto finish;
    }
    for (unsigned i = 0; i < LONG_WORDS; ++i)
        expected[i] = cart[i];
    if (short_window) {
        uint32_t image[bytes / sizeof(uint32_t)];
        memcpy(image, scl_image, bytes);
        image[scl_entry - scl_image] = *scl_short_entry;
        accu_install_code(code, image, bytes);
    } else {
        accu_install_code(code, scl_image, bytes);
    }
    for (unsigned i = 0; i < p->expected; ++i) {
        const unsigned span = p->expected / ORDERS;
        const unsigned order = (i / span) ^ (p->profile == 2 || p->profile == PORTABLE_REVERSE);
        const unsigned cell = order ? span - 1 - i % span : i % span;
        struct scl_row *const r = &p->rows[p->count++];
        r->order = order;
        r->phase = cell / cohort;
        if (short_window) {
            r->words = PORTABLE_WORDS + cell / LATS % LENGTHS;
        } else {
            r->words = cell / (TAPS * LATS) % LENGTHS ? LONG_WORDS : SHORT_WORDS;
            r->tap = cell / LATS % TAPS;
        }
        r->lat = cell % LATS ? LAT_B : LAT_A;
        r->flags = measure(r, p, code);
        p->flags |= r->flags;
        if (r->flags & BAD_PI)
            break;
    }
finish:
    domain(p->after);
    for (unsigned i = 0; i < 4; ++i)
        if (p->after[i] != p->before[i])
            p->flags |= BAD_PI;
    if (accu_refresh_devices_busy())
        p->flags |= BAD_SETUP;
    if (p->count != p->expected)
        p->flags |= BAD_SETUP;
    if (short_window) {
        grade_portable(result, p);
    } else {
        if (!p->flags)
            for (unsigned i = 0; i < p->expected; i += COHORT)
                grade_cohort(p, &p->rows[i]);
        if (!p->flags && p->qualified == UNGRADED)
            accu_skip(result, ACCU_SKIP_BOOT_DEVICE_STATE);
        else
            accu_exact_scored(result, p->flags, BAD_TIME);
    }
    accu_probe_capture(ID, p, offsetof(struct scl_packet, rows) + p->count * sizeof p->rows[0]);
}

static const struct accu_parameter_range ranges[] = {
    {1, 2, 1, "Six-phase SC64 LAT copy, reciprocal starts"},
    {PORTABLE_FORWARD, PORTABLE_REVERSE, 1, "Guarded 4/5-word direct-cart LAT comparison, reciprocal starts"},
};
static const struct accu_parameters parameters = {.ranges = ranges, .range_count = sizeof ranges / sizeof *ranges};
const struct accu_test_meta accu_meta_4153 = {.parameters = &parameters};

ACCU_TEST_TABLE(accu_sp_copy_lat_tests) = {
    {ID, "pi.sp-copy-lat (CPU clocks)", sp_copy_lat,
     .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4153},
    {0},
};
