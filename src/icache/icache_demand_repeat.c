#include "fault.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp/rdp_test.h"
#include "rdp/rdp_vi.h"
#include "rdram_fixtures.h"
#include "scratch_code.h"

#define IDR_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.98.icache_demand_repeat")))
#define IDR_DATA __attribute__((section(".rodata.accu64.after_scopes.final.98.icache_demand_repeat")))

enum {
    MAGIC = 0x49445231, /* IDR1 */
    VISITS = 2, VIDEOS = 2, ENTRIES = 3, DISTANCES = 2, LENGTHS = 2, PLACEMENTS = 2,
    PER_ENTRY = DISTANCES * LENGTHS * PLACEMENTS, ROWS = VISITS * VIDEOS * ENTRIES * PER_ENTRY,
    VISIBLE = 0x13016, WINDOW_H = 0x006c02ec, WINDOW_V = 0x002501ff, EMPTY_V = 0x03ff0000,
    SCAN_WORD = 0x39cf39cf,
    BAD_DEVICE = 1, BAD_CODE = 2, BAD_PHASE = 4, BAD_RETURN = 8,
};

struct cut {
    uint32_t previous, beam_lo, beam_hi, beam, open, close, after, after_count, a, b;
};

struct row {
    uint32_t cohort, flags, a_pc, b_pc;
    struct cut count;
};

struct devices {
    uint32_t vi, origin, width, current, h_start, v_start, h_sync, x_scale, y_scale;
    uint32_t ai_control, ai_len, ai_status, sp, sp_full, sp_busy, dp, mi, pi, si, refresh;
};

struct idr_report {
    uint32_t magic, version, rows, finished, flags, stride;
    uint32_t runner, open, pair, close, scan, tv, control, halfline, launch, reserved;
    struct devices state[VISITS][VIDEOS][2];
    struct row row[ROWS];
};

#define report (*(struct idr_report *)ACCU_SCRATCH(probe_packet))
#define IC_INDEX(slot) ((ACCU_SCRATCH_BASE + ACCU_##slot##_OFFSET) & 0x3fff)

ACCU_SCRATCH_CHECK(idr_a, IDR_HELPER_BYTES, IDR_LINE);
ACCU_SCRATCH_CHECK(idr_near, IDR_HELPER_BYTES, IDR_LINE);
ACCU_SCRATCH_CHECK(idr_near_warm, IDR_HELPER_BYTES, IDR_LINE);
ACCU_SCRATCH_CHECK(idr_far, IDR_HELPER_BYTES, IDR_LINE);
ACCU_SCRATCH_CHECK(idr_far_warm, IDR_HELPER_BYTES, IDR_LINE);
ACCU_SCRATCH_CHECK(idr_runner, IDR_RUNNER_BYTES, IDR_LINE);
ACCU_SCRATCH_BEFORE(idr_a, idr_runner);
ACCU_SCRATCH_BEFORE(idr_runner, idr_near);
ACCU_SCRATCH_BEFORE(idr_near, idr_near_warm);
ACCU_SCRATCH_BEFORE(idr_near_warm, timed_scanout);
ACCU_SCRATCH_BEFORE(timed_scanout, idr_far);
ACCU_SCRATCH_BEFORE(idr_far, idr_far_warm);
ACCU_SCRATCH_BEFORE(idr_far_warm, probe_packet);
_Static_assert(IC_INDEX(idr_a) == IC_INDEX(idr_near) && IC_INDEX(idr_a) == IC_INDEX(idr_far) &&
               IC_INDEX(idr_near_warm) == IC_INDEX(idr_far_warm) &&
               IC_INDEX(idr_runner) + IDR_RUNNER_BYTES <= IC_INDEX(idr_a) &&
               IC_INDEX(idr_a) + IDR_HELPER_BYTES <= IC_INDEX(idr_near_warm) &&
               IC_INDEX(idr_near_warm) + IDR_HELPER_BYTES <= 0x4000,
               "Only the intended demand lines and their possible lookahead aliases can conflict");

_Static_assert(sizeof(struct cut) == IDR_SAMPLE_BYTES && offsetof(struct cut, open) == IDR_OPEN &&
               offsetof(struct cut, b) == IDR_RETURN_B && sizeof(struct row) == 56 &&
               offsetof(struct idr_report, row) == 704 && sizeof report <= ACCU_probe_packet_BYTES,
               "Repeat packet and runner ABI");

extern const uint32_t idr_a0[], idr_a8[], idr_a24[], idr_b0[], idr_b8[], idr_b24[];
extern const uint32_t idr_runner[], idr_open[], idr_pair[], idr_close[];
static volatile uint32_t *const vi = (void *)0xa4400000u;
static const uint32_t *const a_images[] IDR_DATA = {idr_a0, idr_a8, idr_a24};
static const uint32_t *const b_images[] IDR_DATA = {idr_b0, idr_b8, idr_b24};
static const unsigned entry_bytes[] IDR_DATA = {0, 8, 24};
static const unsigned b_offsets[DISTANCES][PLACEMENTS] IDR_DATA = {
    {ACCU_idr_near_warm_OFFSET, ACCU_idr_near_OFFSET},
    {ACCU_idr_far_warm_OFFSET, ACCU_idr_far_OFFSET},
};

static IDR_CODE void snapshot(struct devices *d)
{
    volatile const uint32_t *const ai = (void *)0xa4500000u, *const sp = (void *)0xa4040000u;
    volatile const uint32_t *const pi = (void *)0xa4600010u, *const si = (void *)0xa4800018u;
    volatile const uint32_t *const refresh = (void *)0xa4700010u;
    *d = (struct devices){vi[0], vi[1], vi[2], vi[4], vi[9], vi[10], vi[7], vi[12], vi[13],
                          ai[2], ai[1], ai[3], sp[4], sp[5], sp[6], dpc[DPC_STATUS],
                          *mi_interrupt, *pi, *si, *refresh};
}

static inline __attribute__((always_inline)) bool
device_window_ok(const struct devices *d, bool enabled, uint32_t scan, uint32_t vertical)
{
    return d->vi == (enabled ? VISIBLE : 0) && d->origin == scan &&
           d->width == 320 && d->h_start == (enabled ? WINDOW_H : 0) &&
           d->v_start == vertical && d->h_sync == 3093 &&
           d->x_scale == 0x200 && d->y_scale == 0x400 &&
           !d->ai_control && !d->ai_len && !(d->ai_status & 0xc0000000u) &&
           (d->sp & 0xd) == 1 && !d->sp_busy && !d->sp_full &&
           !(d->dp & (DPC_BUSY | 7)) && !(d->mi & 0x37) && !((d->pi | d->si) & 3) &&
           (d->refresh & 0xff);
}

static IDR_CODE bool device_ok(const struct devices *d, bool visible, uint32_t scan)
{
    return device_window_ok(d, visible, scan, visible ? WINDOW_V : EMPTY_V);
}

static IDR_CODE bool video(bool visible, uint32_t scan)
{
    if (!accu_probe_quiet_ntsc_video())
        return false;
    vi[1] = scan;
    vi[2] = 320;
    vi[3] = 1023;
    vi[11] = 0x000e0204;
    vi[12] = 0x200;
    vi[13] = 0x400;
    if (visible)
        return accu_vi_start_scanout(VISIBLE, WINDOW_H, WINDOW_V);
    __asm__ volatile("sync" ::: "memory");
    return true;
}

static IDR_CODE bool code_intact(const void *dest, const uint32_t *image, unsigned bytes)
{
    volatile const uint32_t *const address = UncachedAddr(dest);
    for (unsigned i = 0; i < bytes / sizeof *address; ++i)
        if (address[i] != image[i])
            return false;
    return true;
}

typedef unsigned (*runner_fn)(uintptr_t, uintptr_t, unsigned, struct cut *);

static IDR_CODE void repeat_entry(unsigned visit, bool visible, unsigned entry, runner_fn run)
{
    void *const a = ACCU_SCRATCH(idr_a);
    accu_install_code(a, a_images[entry], IDR_HELPER_BYTES);
    for (unsigned d = 0; d < DISTANCES; ++d)
        for (unsigned p = 0; p < PLACEMENTS; ++p)
            accu_install_code(accu_scratch + b_offsets[d][p], b_images[entry], IDR_HELPER_BYTES);

    const unsigned byte = entry_bytes[entry];
    for (unsigned step = 0; step < PER_ENTRY; ++step) {
        const unsigned cell = visit ? PER_ENTRY - 1 - step : step;
        const unsigned distance = cell / (LENGTHS * PLACEMENTS);
        const unsigned pairs = cell & 2 ? 16 : 1;
        const unsigned collide = cell % PLACEMENTS;
        struct row *const r = &report.row[report.rows];
        r->cohort = ((((visit * VIDEOS + visible) * ENTRIES + entry) * PER_ENTRY) + cell);
        r->a_pc = (uintptr_t)a + byte;
        r->b_pc = (uintptr_t)accu_scratch + b_offsets[distance][collide] + byte;
        if (run(r->a_pc, r->b_pc, pairs | (visible << 8), &r->count)) {
            r->flags = BAD_PHASE;
        } else {
            const struct cut *const c = &r->count;
            if (c->a != pairs || c->b != pairs)
                r->flags |= BAD_RETURN;
            if (c->open - c->beam_hi < IDR_LAUNCH || c->open - c->beam_hi > IDR_LAUNCH + 16 ||
                c->beam_hi - c->beam_lo > 128 ||
                (visible && (c->previous != IDR_BEAM - 2 || c->beam != IDR_BEAM || c->after != IDR_BEAM)))
                r->flags |= BAD_PHASE;
        }
        report.flags |= r->flags;
        ++report.rows;
    }

    if (!code_intact(a, a_images[entry], IDR_HELPER_BYTES))
        report.flags |= BAD_CODE;
    for (unsigned d = 0; d < DISTANCES; ++d)
        for (unsigned p = 0; p < PLACEMENTS; ++p)
            if (!code_intact(accu_scratch + b_offsets[d][p], b_images[entry], IDR_HELPER_BYTES))
                report.flags |= BAD_CODE;
}

static IDR_CODE void score(struct accu_result *result)
{
    /* Full observed signed calibration bands with one Count of rounding
     * margin. Grade the fastest of the six reciprocal/entry comparisons
     * in each cell and retain every longer visit with refresh enabled. */
    static const struct { int32_t lo, hi; } bounds[] IDR_DATA = {
        {49, 51}, {798, 839}, {45, 48}, {702, 736}, /* stopped, near then far */
        {49, 52}, {884, 897}, {45, 49}, {858, 884}, /* visible */
    };
    int32_t fastest[VIDEOS * DISTANCES * LENGTHS];
    for (unsigned i = 0; i < sizeof fastest / sizeof *fastest; ++i)
        fastest[i] = INT32_MAX;
    for (unsigned i = 0; i < ROWS; i += PLACEMENTS) {
        const struct row *const first = &report.row[i];
        const unsigned reverse = first->cohort % PLACEMENTS;
        const struct cut *const warm = &report.row[i + reverse].count;
        const struct cut *const miss = &report.row[i + 1 - reverse].count;
        const unsigned group = first->cohort / PER_ENTRY / ENTRIES % VIDEOS;
        const unsigned treatment = first->cohort % PER_ENTRY / PLACEMENTS;
        const unsigned band = group * DISTANCES * LENGTHS + treatment;
        const int32_t control = (int32_t)(warm->close - warm->open);
        const int32_t excess = (int32_t)(miss->close - miss->open) - control;
        if (excess < fastest[band])
            fastest[band] = excess;
        const bool repeated = treatment % LENGTHS;
        accu_timing_check(result, control, repeated ? 89 : 7, repeated ? 90 : 7);
    }
    for (unsigned i = 0; i < sizeof fastest / sizeof *fastest; ++i)
        accu_timing_check(result, fastest[i], bounds[i].lo, bounds[i].hi);
}

void IDR_CODE accu_icache_demand_repeat(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);
    memset(&report, 0, sizeof report);

    void *const code = ACCU_SCRATCH(idr_runner);
    void *const plane = ACCU_SCRATCH(timed_scanout);
    report.magic = MAGIC;
    report.version = 1;
    report.stride = sizeof(struct row);
    report.runner = (uintptr_t)code;
    report.open = report.runner + ((uintptr_t)idr_open - (uintptr_t)idr_runner);
    report.pair = report.runner + ((uintptr_t)idr_pair - (uintptr_t)idr_runner);
    report.close = report.runner + ((uintptr_t)idr_close - (uintptr_t)idr_runner);
    report.scan = PhysicalAddr(plane);
    report.tv = get_tv_type();
    report.control = VISIBLE;
    report.halfline = IDR_BEAM;
    report.launch = IDR_LAUNCH;

    accu_install_code(code, idr_runner, IDR_RUNNER_BYTES);
    data_cache_hit_writeback_invalidate(plane, ACCU_timed_scanout_BYTES);
    volatile uint32_t *const pixels = UncachedAddr(plane);
    for (unsigned i = 0; i < ACCU_timed_scanout_BYTES / sizeof *pixels; ++i)
        pixels[i] = SCAN_WORD;
    __asm__ volatile("sync" ::: "memory");

    for (unsigned visit = 0; visit < VISITS; ++visit) {
        for (unsigned order = 0; order < VIDEOS; ++order) {
            const bool visible = order ^ visit;
            struct devices *const state = report.state[visit][visible];
            if (!video(visible, report.scan)) {
                report.flags |= BAD_DEVICE;
                goto finish;
            }
            snapshot(&state[0]);
            if (!device_ok(&state[0], visible, report.scan)) {
                report.flags |= BAD_DEVICE;
                goto finish;
            }
            const uint32_t status = C0_STATUS();
            C0_WRITE_STATUS(status & ~1u);
            for (unsigned i = 0; i < ENTRIES; ++i)
                repeat_entry(visit, visible, visit ? ENTRIES - 1 - i : i, (runner_fn)code);
            C0_WRITE_STATUS(status);
            snapshot(&state[1]);
            if (!device_ok(&state[1], visible, report.scan) ||
                ((state[0].refresh ^ state[1].refresh) & ~0x10000u))
                report.flags |= BAD_DEVICE;
        }
    }

    if (!code_intact(code, idr_runner, IDR_RUNNER_BYTES))
        report.flags |= BAD_CODE;
    for (unsigned i = 0; i < ACCU_timed_scanout_BYTES / sizeof *pixels; ++i)
        if (pixels[i] != SCAN_WORD) {
            report.flags |= BAD_CODE;
            break;
        }

finish:
    report.finished = 1;
    const size_t bytes = offsetof(struct idr_report, row) + report.rows * sizeof(struct row);
    data_cache_hit_writeback(&report, bytes);
    accu_probe_capture(ACCU_ICACHE_REDIRECT_COLLISION, &report, bytes);
    accu_exact(result, report.flags, 0);
    if (!report.flags && report.rows == ROWS)
        score(result);
}

#include "icache_demand_locality.inc"
#include "icache_closed_line.inc"
#include "icache_far_sweep.inc"
#include "icache_vi_compare.inc"
#include "icache_vi_enable.inc"
#include "icache_vi_rows.inc"
