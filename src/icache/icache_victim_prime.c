#include "cpu/count_phase.h"
#include "fault.h"
#include "icache_victim_prime_layout.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp/rdp_test.h"
#include "rdp/rdp_vi.h"
#include "rdram_fixtures.h"
#include "refresh.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <rdk.h>

enum {
    ID = 2420, MAGIC = 0x49565031, /* IVP1 */
    PHASES = 6, VISITS = 2, ENTRIES = 3, PRIMES = 2,
};
enum { RESIDENT, SAME_REGION, OTHER_REGION, INVALID, STATES };
/* Keep the control first for each prime, then reverse the entire matrix. */
enum { CELLS = ENTRIES * PRIMES * PHASES * STATES };
enum {
    BAD_DEVICE = 1, BAD_CODE = 2, BAD_BEAM = 4, BAD_PHASE = 8, BAD_TAG = 16, BAD_RESULT = 32,
    VISIBLE = 0x13016, WINDOW_V = 0x002501ff, SEED = 0x67d93ba8,
    RI_ENABLE = 1u << 17, RI_BANK = 1u << 16,
};

struct sample {
    uint32_t prime_addr, prime_stamp[3], prime_return, prime_data;
    uint32_t stamp[6], beam[2], edge[2], ri[2], tags[2], marker;
};

struct live {
    struct sample sample;
    uint32_t saved_tag[2];
    uint64_t saved_regs[8];
};

struct row {
    uint32_t visit, entry, prime, phase, state, cycles, flags;
    struct sample sample;
};

struct video {
    uint32_t control, origin, width, h_start, v_start, h_sync, v_sync, leap, x_scale, y_scale, busy;
};

struct packet {
    uint32_t magic, version, stride, complete, flags, elapsed;
    uint32_t runner, offer, close, target, near, far, helper_bytes, visits, phases;
    struct video video[2];
    struct row rows[VISITS * CELLS];
};

enum {
    ACCU_ivp_code_OFFSET = ACCU_idr_runner_OFFSET, ACCU_ivp_code_BYTES = IVP_CODE_BYTES,
    ACCU_ivp_live_OFFSET = ACCU_cop1_zero_live_OFFSET, ACCU_ivp_live_BYTES = IVP_LIVE_BYTES,
    ACCU_ivp_other_prime_OFFSET = IVP_OTHER_PRIME - ACCU_SCRATCH_BASE, ACCU_ivp_other_prime_BYTES = 16,
    INDEX_MASK = 0x3fff,
};
ACCU_SCRATCH_CHECK(ivp_code, IVP_CODE_BYTES, IDR_LINE);
ACCU_SCRATCH_CHECK(ivp_live, sizeof(struct live), 16);
ACCU_SCRATCH_BEFORE(idr_a, idl_prime_a);
ACCU_SCRATCH_BEFORE(idl_prime_a, ivp_other_prime);
ACCU_SCRATCH_BEFORE(ivp_other_prime, ivp_code);
ACCU_SCRATCH_BEFORE(ivp_code, ivp_live);
ACCU_SCRATCH_BEFORE(ivp_live, idr_near);
ACCU_SCRATCH_BEFORE(idr_near, timed_scanout);
ACCU_SCRATCH_BEFORE(timed_scanout, idr_far);
_Static_assert(IVP_TARGET == ACCU_SCRATCH_BASE + ACCU_idr_a_OFFSET &&
               IVP_NEAR == ACCU_SCRATCH_BASE + ACCU_idr_near_OFFSET &&
               IVP_FAR == ACCU_SCRATCH_BASE + ACCU_idr_far_OFFSET &&
               IVP_CODE == ACCU_SCRATCH_BASE + ACCU_ivp_code_OFFSET &&
               IVP_LIVE == ACCU_SCRATCH_BASE + ACCU_ivp_live_OFFSET &&
               IVP_PAGE_PRIME == ACCU_SCRATCH_BASE + ACCU_idl_prime_a_OFFSET &&
               (IVP_CODE & INDEX_MASK) + IVP_CODE_BYTES <= (IVP_TARGET & INDEX_MASK) &&
               ((IVP_TARGET ^ IVP_NEAR) & INDEX_MASK) == 0 &&
               ((IVP_TARGET ^ IVP_FAR) & INDEX_MASK) == 0 &&
               ((IVP_TARGET ^ IVP_NEAR) >> 20) == 0 && ((IVP_TARGET ^ IVP_FAR) >> 20) != 0 &&
               ((IVP_TARGET ^ IVP_PAGE_PRIME) >> 11) == 0 &&
               IVP_OTHER_PRIME - IVP_PAGE_PRIME == 0x800,
               "The helper index and prime offsets match across the intended placements");
_Static_assert(sizeof(struct sample) == IVP_SAMPLE_BYTES && offsetof(struct sample, stamp) == IVP_STAMPS &&
               offsetof(struct sample, prime_return) == IVP_PRIME_RETURN &&
               offsetof(struct sample, tags) == IVP_TAGS && offsetof(struct live, saved_tag) == IVP_SAVED_TAG &&
               offsetof(struct live, saved_regs) == IVP_SAVED_REGS && sizeof(struct row) == 112 &&
               offsetof(struct packet, rows) == 148 && sizeof(struct packet) <= ACCU_probe_packet_BYTES,
               "Victim/prime runner and packet layout");

extern const uint32_t ivp_image[], ivp_offer[], ivp_return[], ivp_target[], ivp_target_end[];
static const uintptr_t prepared[STATES] = {IVP_TARGET, IVP_NEAR, IVP_FAR, 0};
static const uint32_t entries[ENTRIES] = {0, 8, 24};
static const uintptr_t prime_addresses[PRIMES] = {IVP_PAGE_PRIME, IVP_OTHER_PRIME};
static volatile uint32_t *const vi = (void *)0xa4400000u;
#define LIVE (*(struct live *)ACCU_SCRATCH(ivp_live))
#define PACKET (*(struct packet *)ACCU_SCRATCH(probe_packet))

static void snapshot(struct video *v)
{
    *v = (struct video){vi[0], vi[1], vi[2], vi[9], vi[10], vi[7], vi[6], vi[8],
                        vi[12], vi[13], accu_refresh_devices_busy()};
}

static bool video_ok(const struct video *v, uint32_t origin)
{
    return v->control == VISIBLE && v->origin == origin && v->width == 320 && !v->h_start &&
           v->v_start == WINDOW_V && v->h_sync == 3093 && v->v_sync == 525 &&
           v->leap == 0x0c150c15 && v->x_scale == 0x200 && v->y_scale == 0x400 && !v->busy;
}

static bool prepare_video(uint32_t origin, uint32_t vertical)
{
    if (!accu_probe_quiet_ntsc_video())
        return false;
    vi[1] = origin;
    vi[2] = 320;
    vi[3] = 1023;
    vi[11] = 0x000e0204;
    vi[12] = 0x200;
    vi[13] = 0x400;
    return accu_vi_start_scanout(VISIBLE, 0, vertical);
}

static uint32_t tag(uintptr_t addr)
{
    return ((addr & 0x1ffff000u) >> 4) | 0x80;
}

static unsigned inspect(struct row *r)
{
    const struct sample *const s = &r->sample;
    unsigned flags = 0;
    const uint32_t state = s->tags[0] & 0xc0;
    if ((r->state == INVALID ? state != 0 :
         (s->tags[0] & 0xffffffc0u) != tag(prepared[r->state])) ||
        (s->tags[1] & 0xffffffc0u) != tag(IVP_TARGET))
        flags |= BAD_TAG;
    if (s->marker != 0x1c40u + r->entry || s->prime_data != SEED)
        flags |= BAD_RESULT;
    const uint32_t half = s->prime_stamp[1] - s->prime_stamp[0] - 1;
    if (!accu_count_phase_cycles(s->stamp, &r->cycles) || half > 1 ||
        s->prime_stamp[2] - s->prime_stamp[0] != 4 ||
        (2 * (s->prime_stamp[2] % 3) + half) % 6 != r->phase ||
        s->prime_return - s->prime_stamp[2] > 128 || s->stamp[2] - s->prime_return > 16)
        flags |= BAD_PHASE;
    if (s->beam[0] < IVP_FIRST_LINE || s->beam[0] > IVP_LAST_LINE || s->beam[0] != s->beam[1] ||
        s->edge[1] - s->edge[0] > 128 ||
        s->prime_stamp[2] - s->edge[1] < IVP_AGE || s->prime_stamp[2] - s->edge[0] > IVP_AGE + 192)
        flags |= BAD_BEAM;
    if (!(s->ri[0] & RI_ENABLE) || ((s->ri[0] ^ s->ri[1]) & ~RI_BANK))
        flags |= BAD_DEVICE;
    return flags;
}

static bool image_intact(uintptr_t address, const uint32_t *image, size_t bytes)
{
    const volatile uint32_t *const backing = UncachedAddr((void *)address);
    for (unsigned i = 0; i < bytes / sizeof *backing; ++i)
        if (backing[i] != image[i])
            return false;
    return true;
}

static void set_prime(uintptr_t address)
{
    data_cache_hit_writeback_invalidate((void *)address, 16);
    volatile uint32_t *const backing = UncachedAddr((void *)address);
    for (unsigned i = 0; i < 4; ++i)
        backing[i] = SEED;
}

static bool prime_intact(uintptr_t address)
{
    const volatile uint32_t *const backing = UncachedAddr((void *)address);
    for (unsigned i = 0; i < 4; ++i)
        if (backing[i] != SEED)
            return false;
    return true;
}

static void capture(struct accu_result *result)
{
    (void)result;
    PACKET.elapsed = TICKS_READ() - PACKET.elapsed;
    accu_probe_capture(ID, &PACKET, offsetof(struct packet, rows) + PACKET.complete * sizeof(struct row));
}

static bool have_both_halves(void)
{
    uint8_t halves[ENTRIES][PRIMES][STATES] = {0};
    for (unsigned i = 0; i < PACKET.complete; ++i) {
        const struct row *const r = &PACKET.rows[i];
        const unsigned half = r->sample.stamp[1] - r->sample.stamp[0] - 1;
        halves[r->entry][r->prime][r->state] |= 1u << half;
    }
    for (unsigned e = 0; e < ENTRIES; ++e)
        for (unsigned p = 0; p < PRIMES; ++p)
            for (unsigned s = 0; s < STATES; ++s)
                if (halves[e][p][s] != 3)
                    return false;
    return true;
}

static void score(struct accu_result *result)
{
    /* At the closed-H late aperture, SC64 gives 43 additional CPU
       clocks for the target-page demand and 50–51 after the other
       prime. The warm six clocks are common to every entry. */
    for (unsigned i = 0; i < PACKET.complete; ++i) {
        const struct row *const r = &PACKET.rows[i];
        const unsigned low = r->state == RESIDENT ? 6 : r->prime ? 56 : 49;
        const unsigned high = low + (r->state != RESIDENT && r->prime != 0);
        accu_timing_check(result, r->cycles, low, high);
        accu_timing_check(result, r->sample.prime_return - r->sample.prime_stamp[2], 21, 22);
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
    PACKET.version = 1;
    PACKET.stride = sizeof(struct row);
    PACKET.elapsed = start;
    PACKET.runner = IVP_CODE;
    PACKET.offer = IVP_CODE + ((uintptr_t)ivp_offer - (uintptr_t)ivp_image);
    PACKET.close = IVP_CODE + ((uintptr_t)ivp_return - (uintptr_t)ivp_image);
    PACKET.target = IVP_TARGET;
    PACKET.near = IVP_NEAR;
    PACKET.far = IVP_FAR;
    PACKET.helper_bytes = (uintptr_t)ivp_target_end - (uintptr_t)ivp_target;
    PACKET.visits = VISITS;
    PACKET.phases = PHASES;

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);
    accu_after_cleanup(capture);
    const uint32_t origin = PhysicalAddr(ACCU_SCRATCH(timed_scanout));
    if (!prepare_video(origin, WINDOW_V)) {
        PACKET.flags = BAD_DEVICE;
        goto finish;
    }
    snapshot(&PACKET.video[0]);
    if (!video_ok(&PACKET.video[0], origin)) {
        PACKET.flags = BAD_DEVICE;
        goto finish;
    }
    accu_install_code((void *)IVP_CODE, ivp_image, IVP_CODE_BYTES);
    for (unsigned i = 0; i < STATES - 1; ++i)
        accu_install_code((void *)prepared[i], ivp_target, PACKET.helper_bytes);
    for (unsigned i = 0; i < PRIMES; ++i)
        set_prime(prime_addresses[i]);
    __asm__ volatile("sync" ::: "memory");

    for (unsigned visit = 0; visit < VISITS; ++visit) {
        for (unsigned i = 0; i < CELLS; ++i) {
            const unsigned cell = visit ? CELLS - 1 - i : i;
            struct row *const r = &PACKET.rows[PACKET.complete];
            r->visit = visit;
            r->phase = cell / STATES % PHASES;
            r->prime = cell / (STATES * PHASES) % PRIMES;
            r->entry = cell / (STATES * PHASES * PRIMES);
            r->state = cell % STATES;
            r->cycles = 0;
            LIVE.sample.prime_addr = (uintptr_t)UncachedAddr((void *)prime_addresses[r->prime]);
            const uintptr_t target = IVP_TARGET + entries[r->entry];
            const uintptr_t resident = prepared[r->state];
            if (((unsigned (*)(uintptr_t, uintptr_t, struct live *, unsigned))IVP_CODE)
                (target, resident, &LIVE, r->phase)) {
                PACKET.flags |= BAD_BEAM;
                goto finish;
            }
            r->sample = LIVE.sample;
            r->flags = inspect(r);
            PACKET.flags |= r->flags;
            ++PACKET.complete;
        }
    }
    snapshot(&PACKET.video[1]);
    if (!video_ok(&PACKET.video[1], origin))
        PACKET.flags |= BAD_DEVICE;
    if (!image_intact(IVP_CODE, ivp_image, IVP_CODE_BYTES))
        PACKET.flags |= BAD_CODE;
    for (unsigned i = 0; i < STATES - 1; ++i)
        if (!image_intact(prepared[i], ivp_target, PACKET.helper_bytes))
            PACKET.flags |= BAD_CODE;
    for (unsigned i = 0; i < PRIMES; ++i)
        if (!prime_intact(prime_addresses[i]))
            PACKET.flags |= BAD_CODE;
finish:
    if (!PACKET.flags && !have_both_halves())
        PACKET.flags |= BAD_PHASE;
    accu_exact(result, PACKET.flags, 0);
    if (!PACKET.flags)
        score(result);
}

#include "icache_victim_phase.inc"
#include "icache_sequential_crossing.inc"
#include "icache_branch_fallthrough.inc"
#include "icache_branch_annul.inc"
#include "icache_index_restart.inc"
#include "icache_refill_signal.inc"


ACCU_TEST_TABLE(accu_icache_victim_prime_tests) = {
    {ID, "cpu.icache-victim-vs-prime (CPU clocks)", ivp_dispatch,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2420},
    {DSC_ID, "cpu.icache-demand-sequential-crossing (CPU clocks)", dsc_test,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2452},
    {BFT_ID, "cpu.icache-branch-fallthrough (CPU clocks)", bft_test,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI | ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_meta_2459},
    {IRP_ID, "cpu.icache-index-restart-page (CPU clocks)", irp_test,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2473},
    {IBW_ID, "cpu.icache-refill-execution-boundary (CPU clocks)", ibw_compact,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {BLA_ID, "cpu.icache-branch-likely (CPU clocks)", bla_test,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI | ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_bla_meta},

    {ISW_ID, "cpu.icache-refill-sp-signal (CPU clocks)", isw_test,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2687},
    {0},
};
