#include "probe_capture.h"
#include "probe_devices.h"
#include "scratch_code.h"
#include "test_policy.h"
#include "rdp_deferred_thaw_layout.h"

#define THAW_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.61.deferred_thaw")))
#define THAW_DATA __attribute__((section(".rodata.accu64.after_scopes.final.61.deferred_thaw")))

enum {
    THAW_CURRENT, THAW_STATUS, THAW_END, THAW_RAW_DP, THAW_HEAD, THAW_LAST, THAW_IRQ_EDGE,
};

enum { THAW_SHAM, THAW_END_ONLY, THAW_QUEUED, THAW_TREATMENTS };
struct thaw_cut { uint16_t age, observer; };
#define THAW_REGS(age) {age, THAW_CURRENT}, {age, THAW_STATUS}, {age, THAW_END}, {age, THAW_RAW_DP}
static const struct thaw_cut thaw_cuts[] THAW_DATA = {
    THAW_REGS(32), THAW_REGS(64), THAW_REGS(96), THAW_REGS(192),
    {32, THAW_HEAD}, {64, THAW_HEAD}, {96, THAW_HEAD}, {192, THAW_HEAD},
    {1536, THAW_HEAD}, {1792, THAW_HEAD}, {1920, THAW_HEAD},
    {1792, THAW_LAST}, {1920, THAW_LAST}, {32, THAW_IRQ_EDGE},
};
#undef THAW_REGS
#define THAW_LATE_REGS(age) {age, THAW_CURRENT}, {age, THAW_STATUS}, {age, THAW_RAW_DP}
static const struct thaw_cut thaw_late_cuts[] THAW_DATA = {
    {32, THAW_CURRENT}, {192, THAW_CURRENT},
    THAW_LATE_REGS(648), THAW_LATE_REGS(672), THAW_LATE_REGS(704),
    THAW_LATE_REGS(736), THAW_LATE_REGS(800), {648, THAW_IRQ_EDGE},
};
#undef THAW_LATE_REGS
enum {
    THAW_MAGIC = 0x54455131, /* TEQ1 */
    THAW_CUTS = sizeof thaw_cuts / sizeof *thaw_cuts,
    THAW_ARMS = 2 * THAW_TREATMENTS * THAW_CUTS, THAW_VISITS = 2, THAW_COUNT = THAW_VISITS * THAW_ARMS,
    THAW_LATE_MAGIC = 0x54455132, /* TEQ2 */
    THAW_LATE_CUTS = sizeof thaw_late_cuts / sizeof *thaw_late_cuts,
    THAW_LATE_GROUPS = 3, THAW_LATE_ARMS = THAW_LATE_GROUPS * THAW_LATE_CUTS,
    BAD_APERTURE = 128,
};

struct thaw_work {
    uint32_t start_reg, end_reg, value, read_reg, age, poll, pixel, start_value;
    uint32_t start_lo, start_hi, offer_lo, offer_hi;
    uint32_t frozen_lo, frozen_current, frozen_status, frozen_end, frozen_mi, frozen_pixel, frozen_hi;
    uint32_t release_lo, release_hi, read_lo, read_hi, read_value, negative_lo, negative_value;
};

struct thaw_row {
    uint32_t sequence, visit, arm, treatment, observer, age, errors;
    uint32_t initial_lo, initial_hi, before_current, before_status;
    struct thaw_work clock;
    uint32_t settled_start, settled_end, settled_current, settled_status, settled_mi, settled_sp;
    uint32_t ack, resumed_current, resumed_mi, resumed_ack, resumed_first, resumed_last;
    uint32_t recovery_current, recovery_status, recovery_mi, recovery_ack;
    uint32_t first_pixel, last_pixel, guard_errors, command_hash;
};

struct thaw_report {
    uint32_t magic, version, count, completed, errors, stride, from, end, surface_address, pc, vi_control, vi_h_start;
    struct thaw_row rows[];
};

#define thaw_live (*(struct thaw_work *)ACCU_SCRATCH(rdp_deferred_thaw_work))
#define thaw_packet (*(struct thaw_report *)ACCU_SCRATCH(probe_packet))

ACCU_SCRATCH_CHECK(rdp_deferred_thaw_work, sizeof(struct thaw_work), 32);
ACCU_SCRATCH_CHECK(rdp_deferred_thaw_code, THAW_IMAGE_BYTES, 32);
_Static_assert(ACCU_SCRATCH_BASE + ACCU_rdp_deferred_thaw_code_OFFSET == THAW_PC &&
               sizeof(struct thaw_work) == THAW_WORK_BYTES &&
               offsetof(struct thaw_work, offer_lo) == THAW_OFFER_LO &&
               offsetof(struct thaw_work, frozen_current) == THAW_FROZEN_CURRENT &&
               offsetof(struct thaw_work, release_lo) == THAW_RELEASE_LO &&
               offsetof(struct thaw_work, negative_value) == THAW_NEGATIVE_VALUE &&
               sizeof(struct thaw_row) == 228 && offsetof(struct thaw_report, rows) == 48 &&
               sizeof thaw_packet + THAW_COUNT * sizeof(struct thaw_row) <= ACCU_probe_packet_BYTES &&
               THAW_LATE_ARMS * THAW_VISITS <= THAW_COUNT,
               "TEQ1 packet and fixed thaw sampler layouts");

static THAW_CODE uint32_t thaw_read_address(unsigned observer)
{
    switch (observer) {
    case THAW_CURRENT: return 0xa4100008;
    case THAW_STATUS: return 0xa410000c;
    case THAW_END: return 0xa4100004;
    case THAW_HEAD: return (uintptr_t)UncachedAddr(surface + 4);
    case THAW_LAST: return (uintptr_t)UncachedAddr(surface + 4 + WIDTH * HEIGHT / 2 - 1);
    default: return 0xa4300008;
    }
}

static THAW_CODE uint32_t thaw_command_hash(void)
{
    const volatile uint32_t *const words = UncachedAddr(list);
    uint32_t h = 2166136261u;
    for (unsigned i = 0; i < LIST_ALLOC / 4; ++i)
        h = (h ^ words[i]) * 16777619u;
    return h;
}

static THAW_CODE void thaw_check_tap(struct thaw_row *r)
{
    const struct thaw_work *const t = &r->clock;
    const uint32_t from = thaw_packet.from, end = thaw_packet.end;
    const uint32_t pending = r->treatment == THAW_QUEUED ? START_VALID | END_VALID : 0;
    const uint32_t busy_mask = (FREEZE | DPC_BUSY) & ~(r->treatment == THAW_END_ONLY ? END_VALID : 0);
    if (t->frozen_current != r->before_current ||
        (t->frozen_status & busy_mask) != (FREEZE | DMA_BUSY | COMMAND_BUSY | pending) ||
        t->frozen_end != end || (t->frozen_mi & MI_DP) || t->frozen_pixel != PREFILL)
        r->errors |= BAD_OFFER;
    if (t->release_lo - t->offer_hi < THAW_AFTER_OFFER ||
        t->release_lo - t->offer_hi >= THAW_AFTER_OFFER + 32 ||
        t->release_hi - t->release_lo >= 32 || t->offer_hi - t->offer_lo >= 32 ||
        t->start_hi - t->start_lo >= 32 || (int32_t)(t->release_lo - t->frozen_hi) < 0 ||
        t->read_lo - t->release_hi < t->age ||
        (r->observer != THAW_IRQ_EDGE && t->read_lo - t->release_hi >= t->age + 32))
        r->errors |= BAD_APERTURE;

    const uint32_t value = t->read_value;
    if ((r->observer == THAW_CURRENT && (value < t->frozen_current || value > end || (value - from) % 8)) ||
        (r->observer == THAW_STATUS && (value & FREEZE)) ||
        (r->observer == THAW_END && value != end))
        r->errors |= BAD_RETIRE;
    if (r->observer == THAW_IRQ_EDGE && r->treatment == THAW_QUEUED && !(value & MI_DP))
        r->errors |= BAD_IRQ;
    if (r->observer == THAW_HEAD || r->observer == THAW_LAST) {
        const unsigned a = value >> 16, b = value & 0xffff;
        const unsigned old = PREFILL & 0xffff, paint = PAINT & 0xffff;
        if (r->arm == TAIL ? value != PREFILL :
            ((a != old && a != paint) || (b != old && b != paint)))
            r->errors |= BAD_PAINT;
    }
}

static THAW_CODE unsigned thaw_guards(uint32_t expected)
{
    unsigned errors = 0;
    const volatile uint32_t *const p = UncachedAddr(surface);
    for (unsigned i = 0; i < SURFACE_WORDS; ++i)
        errors += p[i] != (i < 4 || i >= 4 + WIDTH * HEIGHT / 2 ? GUARD : expected);
    return errors;
}

static THAW_CODE void thaw_finish(struct thaw_row *r)
{
    const uint32_t from = thaw_packet.from, end = thaw_packet.end;
    while (TICKS_READ() - r->clock.release_hi < OBSERVE) {}
    r->settled_start = dpc[DPC_START];
    r->settled_end = dpc[DPC_END];
    r->settled_current = dpc[DPC_CURRENT];
    r->settled_status = dpc[DPC_STATUS];
    r->settled_mi = *mi_interrupt;
    r->settled_sp = *sp_status;
    *mi_mode = CLEAR_DP;
    dma_barrier();
    r->ack = *mi_interrupt;
    const bool retired = r->settled_mi & MI_DP;
    if ((r->treatment != THAW_SHAM) != retired || (r->ack & MI_DP) ||
        (r->settled_mi & 1) || (r->settled_sp & 0xf) != 1)
        r->errors |= BAD_IRQ;

    const bool queued = r->treatment == THAW_QUEUED;
    const uint32_t pending = queued ? START_VALID | END_VALID : 0;
    const uint32_t busy_mask = (START_VALID | END_VALID | FREEZE) &
                               ~(r->treatment == THAW_END_ONLY ? END_VALID : 0);
    if (r->settled_start != (queued ? end : from) || r->settled_end != end ||
        (retired ? r->settled_current < from + TAIL_BYTES + TAIL_QWORDS * 8 || r->settled_current > end :
                   r->settled_current != r->clock.frozen_current) ||
        (r->settled_status & busy_mask) != pending)
        r->errors |= BAD_RETIRE;

    const volatile uint32_t *const p = UncachedAddr(surface);
    const uint32_t expected = r->arm == RASTER ? PAINT : PREFILL;
    r->first_pixel = p[4];
    r->last_pixel = p[4 + WIDTH * HEIGHT / 2 - 1];
    r->guard_errors = thaw_guards(retired ? expected : PREFILL);
    r->command_hash = thaw_command_hash();

    /* Clearing FREEZE without reoffering END can leave the old reader
       parked. Finish that range and ACK its own FullSync first. */
    if (!retired && !queued) {
        dpc[DPC_END] = end;
        dma_barrier();
        const bool resumed = accu_rdp_wait_dp();
        r->resumed_current = dpc[DPC_CURRENT];
        r->resumed_mi = *mi_interrupt;
        *mi_mode = CLEAR_DP;
        dma_barrier();
        r->resumed_ack = *mi_interrupt;
        r->resumed_first = p[4];
        r->resumed_last = p[4 + WIDTH * HEIGHT / 2 - 1];
        r->guard_errors += thaw_guards(expected);
        if (!resumed || !(r->resumed_mi & MI_DP) || (r->resumed_ack & MI_DP) ||
            r->resumed_current < from + TAIL_BYTES + TAIL_QWORDS * 8 || r->resumed_current > end)
            r->errors |= BAD_RECOVERY;
    }
    if (r->guard_errors)
        r->errors |= BAD_PAINT;
    if (!(dpc[DPC_STATUS] & START_VALID))
        dpc[DPC_START] = end;
    dpc[DPC_END] = end + 8;
    dma_barrier();
    const bool recovered = accu_rdp_wait_dp();
    r->recovery_current = dpc[DPC_CURRENT];
    r->recovery_status = dpc[DPC_STATUS];
    r->recovery_mi = *mi_interrupt;
    *mi_mode = CLEAR_DP;
    dma_barrier();
    r->recovery_ack = *mi_interrupt;
    if (!recovered || !(r->recovery_mi & MI_DP) || (r->recovery_ack & MI_DP) ||
        r->recovery_current != end + 8 || (r->recovery_status & (DPC_BUSY | FREEZE)))
        r->errors |= BAD_RECOVERY;
}

extern const uint32_t accu_deferred_thaw_poll[];

static THAW_CODE bool thaw_trial(struct thaw_row *r)
{
    const uint32_t from = thaw_packet.from, end = thaw_packet.end;
    paint_list(r->arm);
    const uint32_t addr = thaw_read_address(r->observer);
    thaw_live = (struct thaw_work){
        .start_reg = r->treatment == THAW_QUEUED ? 0xa4100000 : 0xa410000c,
        .end_reg = r->treatment != THAW_SHAM ? 0xa4100004 : 0xa410000c,
        .value = r->treatment != THAW_SHAM ? end : 0,
        .start_value = r->treatment == THAW_QUEUED ? end : 0,
        .read_reg = addr, .age = r->age, .poll = r->observer == THAW_IRQ_EDGE,
        .pixel = thaw_read_address(r->observer == THAW_LAST ? THAW_LAST : THAW_HEAD),
    };
    dpc[DPC_START] = from;
    r->initial_lo = TICKS_READ();
    dpc[DPC_END] = end;
    dma_barrier();
    r->initial_hi = TICKS_READ();
    if (!accu_rdp_wait_dp()) {
        r->errors |= BAD_PRIOR;
        return false;
    }
    dpc[DPC_STATUS] = SET_FREEZE;
    dma_barrier();
    *mi_mode = CLEAR_DP;
    dma_barrier();
    const uint32_t frozen = TICKS_READ();
    while (TICKS_READ() - frozen < 256) {}
    r->before_current = dpc[DPC_CURRENT];
    r->before_status = dpc[DPC_STATUS];
    if (r->before_current <= from || r->before_current >= from + TAIL_BYTES ||
        (r->before_status & (DPC_BUSY | FREEZE)) != (DMA_BUSY | COMMAND_BUSY | FREEZE))
        r->errors |= BAD_PRIOR;

    ((void (*)(struct thaw_work *))(uintptr_t)THAW_PC)(&thaw_live);
    r->clock = thaw_live;
    thaw_check_tap(r);
    thaw_finish(r);
    return !(r->errors & BAD_RECOVERY);
}

static bool thaw_overlap(int32_t a_lo, int32_t a_hi, int32_t b_lo, int32_t b_hi)
{
    return a_lo <= b_hi && b_lo <= a_hi;
}

static THAW_CODE bool thaw_openings_match(const struct thaw_row *r, const struct thaw_row *control)
{
    const struct thaw_work *const a = &r->clock, *const b = &control->clock;
    return a->frozen_current == b->frozen_current &&
           thaw_overlap(a->release_lo - a->offer_hi, a->release_hi - a->offer_lo,
                        b->release_lo - b->offer_hi, b->release_hi - b->offer_lo) &&
           (r->observer == THAW_IRQ_EDGE ||
            thaw_overlap(a->read_lo - a->release_hi, a->read_hi - a->release_lo,
                         b->read_lo - b->release_hi, b->read_hi - b->release_lo));
}

static THAW_CODE void thaw_check_pairs(struct thaw_report *p, bool late)
{
    for (unsigned i = 0; i < p->count; ++i) {
        struct thaw_row *const r = &p->rows[i];
        if (late) {
            const unsigned group = i % THAW_LATE_ARMS / THAW_LATE_CUTS;
            const struct thaw_row *const sham = &p->rows[i - group * THAW_LATE_CUTS];
            if (!thaw_openings_match(r, sham) ||
                (group == 2 && !thaw_openings_match(r, &p->rows[i - THAW_LATE_CUTS])))
                r->errors |= BAD_APERTURE;
            /* The two mapped lists at the fixed address differ only at
               the PipeSync opcode. Check the full backed list after the cut. */
            if (r->command_hash != (r->arm == TAIL_NO_PIPE ? 0x3e0c982bu : 0x4f0c982bu))
                r->errors |= BAD_TAIL;
        } else {
            const struct thaw_row *const sham = &p->rows[i - r->treatment * THAW_CUTS];
            if (!thaw_openings_match(r, sham))
                r->errors |= BAD_APERTURE;
            if (r->command_hash != sham->command_hash)
                r->errors |= BAD_TAIL;
        }
        p->errors |= r->errors;
    }
}

static THAW_CODE void thaw_score(const struct thaw_report *p)
{
    /* Direct NTSC captures. At +32 the matching apertures straddle
       the first visible cursor step. Later samples require progress. */
    static const uint32_t cursor_min[] THAW_DATA = {0, 0xa0, 0x108, 0x230};
    static const uint32_t cursor_max[] THAW_DATA = {0x78, 0x118, 0x1a8, 0x320};
    accu_timing_relative();
    for (unsigned i = 0; i < THAW_COUNT; ++i) {
        const struct thaw_row *const r = &p->rows[i];
        const struct thaw_work *const t = &r->clock;
        if (r->observer == THAW_CURRENT) {
            const uint32_t cursor = t->read_value - t->frozen_current;
            const unsigned cut = i % THAW_CUTS / 4;
            accu_timing_in_range(cursor, r->treatment == THAW_SHAM ? 0 : cursor_min[cut],
                                         r->treatment == THAW_SHAM ? 0 : cursor_max[cut]);
        }
        if (r->observer == THAW_IRQ_EDGE && r->treatment != THAW_SHAM) {
            const uint32_t lo = t->negative_lo ? t->negative_lo : t->release_lo;
            accu_timing_overlaps(lo - t->release_hi, t->read_hi - t->release_lo,
                                 r->arm == TAIL ? 704 : 1850, r->arm == TAIL ? 784 : 1944);
        }
    }
}

static THAW_CODE void thaw_late_score(const struct thaw_report *p)
{
    /* Direct NTSC scouts at the actual read apertures. Keep the early
       TEQ1 allowance and allow a late fetch step at either side of the
       observed cursor envelopes. CURRENT can stop short of mapped END. */
    static const struct { uint16_t lo, hi; } limits[] THAW_DATA = {
        {0xf0, 0x168}, {0x320, 0x410}, {0xa30, 0xb70}, {0xa80, 0xbc0},
        {0xb10, 0xc10}, {0xb70, 0xc10}, {0xbf0, 0xc10},
    };
    accu_timing_relative();
    for (unsigned i = 0; i < p->count; ++i) {
        const struct thaw_row *const r = &p->rows[i];
        const struct thaw_work *const t = &r->clock;
        if (r->observer == THAW_CURRENT) {
            const unsigned slot = i % THAW_LATE_CUTS;
            const unsigned cut = slot < 2 ? slot : 2 + (slot - 2) / 3;
            const uint32_t parked = t->frozen_current - p->from;
            accu_timing_in_range(t->read_value - p->from,
                r->treatment == THAW_SHAM ? parked : limits[cut].lo,
                r->treatment == THAW_SHAM ? parked : limits[cut].hi);
        }
        if (r->observer == THAW_IRQ_EDGE && r->treatment != THAW_SHAM) {
            const uint32_t lo = t->negative_lo ? t->negative_lo : t->release_lo;
            const bool nop = r->arm == TAIL_NO_PIPE;
            /* Each raw-MI envelope includes one additional polling slot.
               One-shot MI observations retain their own unscored phase. */
            accu_timing_overlaps(lo - t->release_hi, t->read_hi - t->release_lo,
                                 nop ? 688 : 712, nop ? 734 : 794);
        }
    }
}

static THAW_CODE void deferred_thaw_scope(struct accu_result *result, bool late)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_video(result))
        return;
    if (!accu_probe_quiet_ntsc_video() || (*sp_status & 0xf) != 1 || (*mi_interrupt & 1)) {
        accu_exact(result, BAD_PRIOR, 0);
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_install_code(ACCU_SCRATCH(rdp_deferred_thaw_code), accu_deferred_thaw_poll, THAW_IMAGE_BYTES);
    const volatile uint32_t *const vi = (void *)0xa4400000;
    struct thaw_report *const p = &thaw_packet;
    const unsigned arms = late ? THAW_LATE_ARMS : THAW_ARMS;
    const unsigned cuts = late ? THAW_LATE_CUTS : THAW_CUTS;
    const struct thaw_cut *const schedule = late ? thaw_late_cuts : thaw_cuts;
    const unsigned bytes = sizeof *p + THAW_VISITS * arms * sizeof(struct thaw_row);
    memset(p, 0, bytes);
    p->magic = late ? THAW_LATE_MAGIC : THAW_MAGIC;
    p->version = 1;
    p->count = THAW_VISITS * arms;
    p->stride = sizeof(struct thaw_row);
    p->from = bus(list);
    p->end = p->from + LIST_BYTES;
    p->surface_address = bus(surface + 4);
    p->pc = THAW_PC;
    p->vi_control = vi[0];
    p->vi_h_start = vi[9];
    for (unsigned v = 0; v < THAW_VISITS; ++v)
        for (unsigned step = 0; step < arms; ++step) {
            const unsigned slot = v ? arms - step - 1 : step;
            struct thaw_row *const r = &p->rows[v * arms + slot];
            const struct thaw_cut c = schedule[slot % cuts];
            const unsigned group = slot / cuts;
            r->sequence = v * arms + step + 1;
            r->visit = v;
            r->arm = late ? (group == 2 ? TAIL_NO_PIPE : TAIL) : (group >= THAW_TREATMENTS ? RASTER : TAIL);
            r->treatment = late ? (group ? THAW_QUEUED : THAW_SHAM) : group % THAW_TREATMENTS;
            r->observer = c.observer;
            r->age = c.age;
            const bool done = thaw_trial(r);
            ++p->completed;
            p->errors |= r->errors;
            if (!done)
                goto finish;
        }
    thaw_check_pairs(p, late);
finish:
    data_cache_hit_writeback(p, bytes);
    accu_probe_capture(RDP_DEFERRED_SYNC_ID, p, bytes);
    accu_exact(result, p->errors, 0);
    if (!p->errors) {
        if (late)
            thaw_late_score(p);
        else
            thaw_score(p);
    }
}

static const struct accu_parameter_range thaw_ranges[] = {
    {RDP_DEFERRED_THAW_SCOPE, RDP_DEFERRED_THAW_SCOPE, 1, "Equal END thaw"},
    {RDP_DEFERRED_PIPE_SCOPE, RDP_DEFERRED_PIPE_SCOPE, 1, "Thaw PipeSync"},
};
static const struct accu_parameters thaw_parameters = {.ranges = thaw_ranges, .range_count = 2};
const struct accu_test_meta accu_meta_1124 = {.parameters = &thaw_parameters};
