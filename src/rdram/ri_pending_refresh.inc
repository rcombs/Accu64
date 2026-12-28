#include "refresh_pause.h"
#include "scope_mailbox.h"

/* RPR1. Keep the RPN1 owner, follower, and DMEM sample instructions
   fixed. The elapsed sham and pause fit the same rising BANK window
   with stock H_SYNC/LEAP. Only the pause clears RI_REFRESH.ENABLE.
   See the Nintendo RCP register definitions for RI_REFRESH[17:16]. */
enum {
    RPR_FORWARD = 4, RPR_REVERSE, RPR_MAGIC = 0x52505231,
    RPR_STOCK = 0, RPR_SHAM, RPR_PAUSE, RPR_STATES,
    RPR_CALIBRATIONS = 6, RPR_CAPACITY = 768,
    RPR_BAD_WINDOW = 128, RPR_LATE_TAP = 256, RPR_OFFER = 52, RPR_RETIRE_AGE = 512,
};
enum { RPR_MIDDLE = 1, RPR_TAIL = 2, RPR_FOLLOW = 4, RPR_FULL = 8 };

struct rpr_cut { uint16_t tap, observations; };

/* Flanks and coarse cuts from RPN1, followed by denser cuts of the
   same paths around each publication. An equal tap shares its donor
   within a mode. Every transfer is launched independently. */
static const struct rpr_cut rpr_solo_short[] = {
    {4, RPR_FOLLOW}, {20, RPR_FOLLOW}, {48, RPR_FOLLOW}, {256, RPR_FOLLOW},
    {10, RPR_FOLLOW}, {12, RPR_FOLLOW}, {13, RPR_FOLLOW}, {14, RPR_FOLLOW},
    {16, RPR_FOLLOW}, {17, RPR_FOLLOW}, {18, RPR_FOLLOW},
};
static const struct rpr_cut rpr_solo_owner[] = {
    {4, RPR_MIDDLE | RPR_TAIL}, {48, RPR_MIDDLE}, {76, RPR_TAIL}, {112, RPR_TAIL},
    {256, RPR_TAIL}, {20, RPR_MIDDLE}, {24, RPR_MIDDLE}, {28, RPR_MIDDLE},
    {32, RPR_MIDDLE}, {84, RPR_TAIL}, {92, RPR_TAIL}, {100, RPR_TAIL},
};
static const struct rpr_cut rpr_queued[] = {
    {4, RPR_MIDDLE | RPR_TAIL | RPR_FOLLOW | RPR_FULL},
    {48, RPR_MIDDLE}, {76, RPR_TAIL | RPR_FOLLOW}, {112, RPR_TAIL | RPR_FOLLOW},
    {184, RPR_TAIL | RPR_FOLLOW}, {256, RPR_TAIL | RPR_FOLLOW},
    {24, RPR_MIDDLE}, {28, RPR_MIDDLE}, {31, RPR_MIDDLE}, {32, RPR_MIDDLE},
    {33, RPR_MIDDLE}, {36, RPR_MIDDLE},
    {96, RPR_TAIL | RPR_FOLLOW}, {97, RPR_TAIL | RPR_FOLLOW}, {98, RPR_TAIL | RPR_FOLLOW},
    {120, RPR_TAIL | RPR_FOLLOW}, {128, RPR_TAIL | RPR_FOLLOW}, {136, RPR_TAIL | RPR_FOLLOW},
    {144, RPR_TAIL | RPR_FOLLOW}, {151, RPR_TAIL | RPR_FOLLOW}, {152, RPR_TAIL | RPR_FOLLOW},
    {153, RPR_TAIL | RPR_FOLLOW}, {160, RPR_TAIL | RPR_FOLLOW},
    {168, RPR_TAIL | RPR_FOLLOW}, {169, RPR_TAIL | RPR_FOLLOW}, {170, RPR_TAIL | RPR_FOLLOW},
};
static const struct { const struct rpr_cut *cuts; unsigned count; } rpr_modes[] = {
    {rpr_solo_short, RPN_COUNT(rpr_solo_short)},
    {rpr_solo_owner, RPN_COUNT(rpr_solo_owner)},
    {rpr_queued, RPN_COUNT(rpr_queued)},
};
static const unsigned rpr_observers[] = {RPN_WORD_AFTER, RPN_TAIL, RPN_HEAD, RPN_FULL};

struct rpr_row {
    uint32_t arm;
    struct refresh_pause guard;
    uint32_t rise[2], forecast[2], ri_open, restore[2], halted_at;
    struct rpn_row sample;
};

struct rpr_packet {
    uint32_t magic, version, stride, expected, count, flags, profile, elapsed;
    uint32_t origin, code, owner_pc, release_pc, rsp_offer, rsp_tap, rsp_break;
    uint32_t h_sync, leap, ri, ri_mode, ri_config, ri_select, ri_final;
    uint32_t fit[2], calibration_count;
    struct rpn_trace calibration[RPR_CALIBRATIONS];
    struct rpr_row rows[RPR_CAPACITY];
};

/* The parent preflight state supplies the shared RPN1 phase and tags. */
enum { RPR_OFFSET = (offsetof(struct rpn_packet, rows) + 31) & ~31u };
#define RPR_REPORT (*(struct rpr_packet *)(ACCU_SCRATCH(probe_packet) + RPR_OFFSET))
_Static_assert(RPR_OFFSET + sizeof RPR_REPORT <= ACCU_probe_packet_BYTES &&
    sizeof(struct rpr_row) == 296 && offsetof(struct rpr_packet, rows) == 964,
    "RPR1 packet layout");

static volatile uint32_t rpr_armed;
static exception_handler_t rpr_previous;

static void rpr_resume(void)
{
    if (rpr_armed) {
        const uint32_t now = rpn_ri[4];
        if ((now ^ rpr_armed) & ~BANK)
            refresh_write(RI + 16, (rpr_armed & ~BANK) | (now & BANK));
        rpr_armed = 0;
    }
}

static void rpr_fault(exception_t *exception)
{
    rpr_resume();
    rpr_previous(exception);
}

static void rpr_restore(void)
{
    rpr_resume();
    register_exception_handler(rpr_previous);
    accu_probe_restore_rdp_sp_video();
}

static bool rpr_unchanged(void)
{
    return (rpn_ri[4] & ~BANK) == RPR_REPORT.ri &&
        rpn_ri[0] == RPR_REPORT.ri_mode && rpn_ri[1] == RPR_REPORT.ri_config &&
        rpn_ri[3] == RPR_REPORT.ri_select;
}

static void rpr_capture(struct accu_result *result)
{
    RPR_REPORT.elapsed = TICKS_READ() - RPR_REPORT.elapsed;
    RPR_REPORT.ri_final = rpn_ri[4];
    if (!rpr_unchanged())
        RPR_REPORT.flags |= RPN_BAD_RI;
    if (RPR_REPORT.count != RPR_REPORT.expected)
        RPR_REPORT.flags |= RPN_BAD_SETUP;
    if (result->kind != ACCU_FAULT)
        accu_exact(result, RPR_REPORT.flags, 0);
    accu_probe_capture(RPN_ID, &RPR_REPORT, offsetof(struct rpr_packet, rows) +
                       RPR_REPORT.count * sizeof(struct rpr_row));
}

static bool rpr_calibrate(void)
{
    uint32_t low = 2800, high = 3100;
    /* Intersect the fall-minus-rise intervals. H_SYNC and LEAP have
       equal line lengths. The rising-window pair uses this fit plus
       the uncertainty of its own new BANK bracket. */
    for (unsigned i = 0; i < RPR_CALIBRATIONS; ++i) {
        struct rpn_row row = {.age = RPN_EDGE_BEFORE, .role = RPN_EDGE,
                              .source = RPN_SP_SAME};
        rpn_visit(&row);
        RPR_REPORT.calibration[RPR_REPORT.calibration_count++] = row.trace;
        if (row.flags)
            return false;
        const struct rpn_edge *const e = row.trace.reference;
        const uint32_t lo = e[1].lo - e[0].hi, hi = e[1].hi - e[0].lo;
        if (lo > low)
            low = lo;
        if (hi < high)
            high = hi;
    }
    RPR_REPORT.fit[0] = low;
    RPR_REPORT.fit[1] = high;
    return low <= high && low >= 2900 && high <= 3050;
}

static void rpr_visit(struct rpr_row *r)
{
    struct rpn_row *const sample = &r->sample;
    const bool stock = r->arm == RPR_STOCK;
    const bool automatic = r->arm != RPR_PAUSE;
    /* Prepare CPU/RSP code, DMEM, and the final cached live record
       before acquiring a fresh BANK bracket. The copied CPU image
       warms its complete path again before either launch. */
    const uint32_t instruction = stock ? *rpn_anchor_start :
        0x10000000u | (uint16_t)(rpn_external_epoch - rpn_anchor_start - 1);
    rpn_patch(rpn_anchor_start, instruction);
    if (!rpn_prepare_visit(sample))
        return;

    if (!stock) {
        if (!refresh_pause_guard(&rpr_armed, &r->guard, true, automatic)) {
            sample->flags = RPR_BAD_WINDOW;
            return;
        }
        r->ri_open = rpn_ri[4];
        r->rise[0] = r->guard.lower;
        r->rise[1] = r->guard.upper;
        r->forecast[0] = r->rise[0] + RPR_REPORT.fit[0];
        r->forecast[1] = r->rise[1] + RPR_REPORT.fit[1];
        RPN_LIVE.trace.epoch = r->forecast[0] + (r->forecast[1] - r->forecast[0]) / 2;
        const uint32_t remaining = RPN_LIVE.trace.epoch - TICKS_READ();
        const unsigned expected = automatic ? RPR_REPORT.ri : RPR_REPORT.ri & ~ENABLE;
        if (remaining < 1500 || remaining > 3100 || (r->ri_open & ~BANK) != expected ||
            r->guard.upper - r->guard.lower > 92 || r->guard.written - r->guard.lower > 600) {
            rpr_resume();
            sample->flags = RPR_BAD_WINDOW;
            return;
        }
    } else {
        r->ri_open = sample->ri_before;
    }

    const unsigned error = rpn_launch();
    /* Cause.IP2 captures the fixed RSP tap. Give the owner and follower
       a Count-only drain, then sample terminal SP state once. */
    if (!error) {
        const uint32_t deadline = RPN_LIVE.trace.epoch + RPR_RETIRE_AGE;
        while ((int32_t)(TICKS_READ() - deadline) < 0) {}
        rpn_readback(sample, false);
    }
    r->halted_at = TICKS_READ();
    r->restore[0] = TICKS_READ();
    rpr_resume();
    r->restore[1] = TICKS_READ();
    sample->trace = RPN_LIVE.trace;
    if (error) {
        sample->flags = RPN_BAD_SETUP;
        return;
    }

    unsigned flags;
    if (stock) {
        const struct rpn_edge *const e = sample->trace.reference;
        r->rise[0] = e[2].lo;
        r->rise[1] = e[2].hi;
        r->forecast[0] = e[2].lo + (e[1].lo - e[0].hi);
        r->forecast[1] = e[2].hi + (e[1].hi - e[0].lo);
        flags = rpn_phase(sample);
    } else {
        flags = rpn_active_phase(sample);
        if (r->restore[1] - r->guard.opened > 4000)
            flags |= RPR_BAD_WINDOW;
    }
    const struct rpn_trace *const t = &sample->trace;
    const int32_t owner = t->owner[0] - t->epoch;
    const int32_t release = t->release[0] - t->epoch;
    if (owner < -170 || owner > -145 || release < -125 || release > -100 || !rpr_unchanged())
        flags |= RPN_BAD_PHASE;
    if (sample->role == RPN_OBSERVE && sample->tap == RPR_LATE_TAP &&
        ((sample->observer == RPN_HEAD && sample->observed != RPN_SP_TAG) ||
         (sample->observer == RPN_TAIL && sample->observed != sample->tail)))
        flags |= RPN_BAD_CONTROL;
    rpn_finish_visit(sample, flags);
}

static void rpr_take(unsigned arm, unsigned mode, unsigned geometry, unsigned observer, unsigned tap)
{
    ++RPR_REPORT.expected;
    if (RPR_REPORT.flags & (RPN_BAD_SETUP | RPR_BAD_WINDOW))
        return;
    if (RPR_REPORT.count >= RPR_CAPACITY) {
        RPR_REPORT.flags |= RPN_BAD_SETUP;
        return;
    }
    struct rpr_row *const r = &RPR_REPORT.rows[RPR_REPORT.count++];
    *r = (struct rpr_row){.arm = arm, .sample = {
        .mode = mode, .geometry = geometry, .source = RPN_REPORT.source[geometry],
        .role = observer == RPN_TAP_MARKER || observer == RPN_OFFER_MARKER ? RPN_DONOR : RPN_OBSERVE,
        .observer = observer, .offer = RPR_OFFER, .tap = tap,
    }};
    rpr_visit(r);
    RPR_REPORT.flags |= r->sample.flags;
}

static unsigned rpr_order(unsigned i, unsigned count, bool reverse)
{
    return reverse ? count - 1 - i : i;
}

static void rpr_plan(bool reverse)
{
    for (unsigned g = 0; g < 2; ++g)
        for (unsigned m = 0; m < RPN_COUNT(rpr_modes); ++m) {
            const unsigned geometry = rpr_order(g, 2, reverse);
            const unsigned mode = rpr_order(m, RPN_COUNT(rpr_modes), reverse);
            const unsigned count = rpr_modes[mode].count;
            for (unsigned c = 0; c <= count; ++c) {
                const unsigned cut = rpr_order(c, count + 1, reverse);
                for (unsigned a = 0; a < RPR_STATES; ++a) {
                    const unsigned arm = rpr_order(a, RPR_STATES, reverse);
                    if (cut == count) {
                        rpr_take(arm, mode, geometry, RPN_OFFER_MARKER, RPR_LATE_TAP);
                        continue;
                    }
                    const struct rpr_cut sample = rpr_modes[mode].cuts[cut];
                    for (unsigned o = 0; o <= RPN_COUNT(rpr_observers); ++o) {
                        const unsigned probe = rpr_order(o, RPN_COUNT(rpr_observers) + 1, reverse);
                        if (probe == RPN_COUNT(rpr_observers))
                            rpr_take(arm, mode, geometry, RPN_TAP_MARKER, sample.tap);
                        else if (sample.observations & (1 << probe))
                            rpr_take(arm, mode, geometry, rpr_observers[probe], sample.tap);
                    }
                }
            }
        }
}

static void rpr_run(struct accu_result *result, unsigned profile)
{
    struct accu_scope_selection selection;
    if (sys_reset_type() != RESET_COLD || !accu_scope_read_selection(&selection) ||
        selection.version != ACCU_SCOPE_CONFIG_VERSION || selection.id != RPN_ID ||
        selection.parameter != profile) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    rpr_armed = 0;
    rpr_previous = register_exception_handler(rpr_fault);
    accu_on_cleanup(rpr_restore);
    C0_WRITE_STATUS(C0_STATUS() & ~1u);

    memset(&RPR_REPORT, 0, offsetof(struct rpr_packet, rows));
    RPR_REPORT.magic = RPR_MAGIC;
    RPR_REPORT.version = 2;
    RPR_REPORT.profile = profile;
    RPR_REPORT.elapsed = TICKS_READ();
    RPR_REPORT.stride = sizeof(struct rpr_row);
    RPR_REPORT.code = RPN_CODE;
    RPR_REPORT.owner_pc = rpn_pc_cpu(rpn_start_owner);
    RPR_REPORT.release_pc = rpn_pc_cpu(rpn_release);
    RPR_REPORT.rsp_offer = rpn_pc_rsp(rpn_rsp_offer);
    RPR_REPORT.rsp_tap = rpn_pc_rsp(rpn_rsp_tap);
    RPR_REPORT.rsp_break = rpn_pc_rsp(rpn_rsp_break);
    RPR_REPORT.ri = RPN_REPORT.ri = rpn_ri[4] & ~BANK;
    RPR_REPORT.ri_mode = rpn_ri[0];
    RPR_REPORT.ri_config = rpn_ri[1];
    RPR_REPORT.ri_select = rpn_ri[3];
    RPN_REPORT.source[0] = RPN_SP_SAME;
    RPN_REPORT.source[1] = RPN_SP_CROSS;
    RPN_REPORT.rsp_break = RPR_REPORT.rsp_break;
    accu_after_cleanup(rpr_capture);
    const unsigned bytes = 4 * (rpn_end - rpn_image);
    if (RPR_REPORT.ri != BASE || (RPR_REPORT.ri_mode & 3) != MODE_NORMAL || accu_refresh_devices_busy() ||
        bytes > ACCU_cache_pressure_code_BYTES || rpn_pc_rsp(rpn_rsp_end) > 4096 ||
        !accu_guard_rcp_origin(&RPN_REPORT.origin) || !accu_probe_quiet_ntsc_video()) {
        RPR_REPORT.flags = RPN_BAD_SETUP;
        return;
    }
    RPR_REPORT.origin = RPN_REPORT.origin;
    RPR_REPORT.h_sync = rpn_vi[7];
    RPR_REPORT.leap = rpn_vi[8];
    const unsigned total = REFRESH_NTSC_TOTAL;
    if (rpn_vi[0] || rpn_vi[9] || rpn_vi[10] != 0x03ff0000 ||
        RPR_REPORT.h_sync != total || RPR_REPORT.leap != (total << 16 | total)) {
        RPR_REPORT.flags = RPN_BAD_SETUP;
        return;
    }

    rpn_mi[3] = 0x556;
    rpn_seed();
    accu_install_code((void *)(uintptr_t)RPN_CODE, rpn_image, bytes);
    for (unsigned i = 0; i < (unsigned)(rpn_rsp_end - rpn_rsp); ++i)
        rpn_imem[RPN_RSP_START / 4 + i] = rpn_rsp[i];
    dma_barrier();
    if (!rpr_calibrate()) {
        RPR_REPORT.flags = RPN_BAD_PHASE;
        return;
    }
    rpr_plan(profile == RPR_REVERSE);
}

static const struct accu_parameter_range rpn_parameters[] = {
    {ACCU_RECIPROCAL_FORWARD, ACCU_RECIPROCAL_COMPACT, 1, "Forward, reverse, compact"},
    {RPR_FORWARD, RPR_REVERSE, 1, "Cold guarded pause and elapsed sham"},
};
static const struct accu_parameters rpn_schema = {
    .ranges = rpn_parameters, .range_count = RPN_COUNT(rpn_parameters),
};
const struct accu_test_meta accu_meta_4031 = {.parameters = &rpn_schema};
