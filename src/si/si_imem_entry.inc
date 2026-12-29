#include "refresh_pause.h"

#define IFL_TEXT __attribute__((noipa, section(".text.accu64.after_scopes.final.481.si_imem_entry")))
#define IFL_RODATA __attribute__((section(".rodata.accu64.after_scopes.final.481.si_imem_entry")))

/* IFL1 searches the worker's opening without issuing any PIF read.
   The independent BANK markers locate the opportunity after the visit. */
enum {
    IFL_MAGIC = 0x49464c31, IFL_FIRST = -56, IFL_LAST = 8,
    IFL_SWEEP = 2 * (IFL_LAST - IFL_FIRST + 1), IFL_ROWS = IFL_SWEEP + 4,
    IFL_SENTINEL = 0x13579bdf, IFL_QUIET = 144,
    IFT_AGES = 4, IFT_OFFSETS = 6, IFT_SWEEP = 2 * IFT_AGES * IFT_OFFSETS,
    IFT_ROWS = IFT_SWEEP + 4, IFT_QUIET = 192,
};

static const int ift_offset[IFT_OFFSETS] IFL_RODATA = {-44, -41, -38, -36, -34, -31};
static const unsigned ift_lines[IFT_AGES] IFL_RODATA = {0, 2, 18, 65};

struct ifl_launch {
    uint32_t target, half, data, entry, use, value, open[3], close[3];
    uint32_t tag_before, tag_after, padding[2];
};

struct ifl_trial {
    int32_t offset;
    uint32_t phase, flags, error, attempts;
    struct refresh_pause guard;
    uint32_t paused, resume_lo, resume_hi, restored;
    struct ifl_launch launch;
};

struct ifl_row {
    struct ifl_trial trial;
    struct ifl_bank_train bank;
};

struct ift_row {
    struct ifl_trial trial;
    struct ifl_bank_header after;
    ifl_bank_marker marker[IFL_TURN_GROUPS * IFL_MARKERS];
    struct ifl_bank_train before;
    int32_t schedule_lo, schedule_hi;
    uint32_t wait_lines;
};

struct ifl_packet {
    uint32_t magic, version, profile, stride, count, flags, horizontal, leap;
    uint32_t ri, period, markers, groups, span, elapsed, worker, dispatch;
    uint32_t pif[2][WORDS];
    struct prb_group witness;
    uint8_t rows[];
};

extern const uint32_t ifl_image[], ifl_image_end[];
extern const uint32_t ift_bank_image[], ift_bank_end[];

_Static_assert(offsetof(struct ifl_launch, entry) == IFL_ENTRY &&
               offsetof(struct ifl_launch, open) == IFL_OPEN &&
               offsetof(struct ifl_launch, close) == IFL_CLOSE &&
               offsetof(struct ifl_launch, tag_after) == IFL_TAG_AFTER &&
               sizeof(struct ifl_launch) == IFL_LIVE_BYTES &&
               offsetof(struct ifl_row, bank) + offsetof(struct ifl_bank_train, marker) == 140 &&
               offsetof(struct ift_row, marker) == 140 &&
               IFL_LIVE + IFL_LIVE_BYTES <= IFL_CODE &&
               IFL_BANK_CODE + 0x800 <= IFA_DISPATCH &&
               sizeof(struct ifl_packet) + sizeof(struct pfr_sp_save) +
                   IFL_ROWS * sizeof(struct ifl_row) <= ACCU_probe_packet_BYTES &&
               sizeof(struct ifl_packet) + sizeof(struct pfr_sp_save) +
                   IFT_ROWS * sizeof(struct ift_row) <= ACCU_probe_packet_BYTES,
               "IFL1 timed gate, marker storage and saved IMEM are disjoint");

static volatile uint32_t ifl_armed;

static IFL_TEXT void ifl_resume(void)
{
    if (ifl_armed) {
        const uint32_t ri = refresh_read(DLH_RI);
        refresh_write(DLH_RI, (ifl_armed & ~DLH_RI_BANK) | (ri & DLH_RI_BANK));
        ifl_armed = 0;
    }
}

static IFL_TEXT void ifl_cleanup(void)
{
    ifl_resume();
    ifa_cleanup();
}

static IFL_TEXT bool ifl_period_bounds(const ifl_bank_marker *marker, unsigned far_index, uint32_t period[2])
{
    for (unsigned i = 0; i < IFL_MARKERS; ++i) {
        const uint32_t *const near = marker[i];
        const uint32_t *const far = marker[far_index + i];
        if (!((near[1] ^ near[8]) & DLH_RI_BANK) || !((far[1] ^ far[8]) & DLH_RI_BANK))
            continue;
        /* The first and last reads bracket one change in each group.
           Allow the full confirmation read after the final opening tap.
           H_SYNC labels the ordinal. The two brackets bound the period. */
        const uint32_t elapsed = far[0] - near[0];
        if ((elapsed + IFH_PERIOD / 2) / IFH_PERIOD != IFL_SPAN)
            return false;
        period[0] = (far[0] - near[7] - 64) / IFL_SPAN;
        period[1] = (far[7] + 64 - near[0] + IFL_SPAN - 1) / IFL_SPAN;
        return true;
    }
    return false;
}

/* ROS1 return shape (tools/ros_slot_fit.py), used only to aim the launch.
   Times are in quarter Count on the pre-marker anchor. The exact Count
   conversion follows VR4300 User's Manual §6.3.3. */
static IFL_TEXT void ift_predict(struct ift_row *row, uint32_t origin)
{
    const uint32_t base = row->before.header.anchor[0];
    int lo = 0, hi = 4 * (row->before.header.anchor[1] - base);
    for (unsigned i = 0; i < IFL_GROUPS * IFL_MARKERS; ++i) {
        const uint32_t *const m = row->before.marker[i];
        if (!((m[8] ^ m[1]) & DLH_RI_BANK))
            continue;
        const unsigned half = m[3] - m[2] - 1;
        const unsigned residue = (2 * ((m[2] - origin) % 3) + half + 9) % 3;
        const unsigned silent = 33 + (residue == 1);
        const int elapsed = 2 * (int)(m[5] - m[2]) + (int)(m[6] - m[5] - 1) - (int)half;
        const int excess = elapsed - (int)silent;
        const bool new_bank = (m[4] ^ m[1]) & DLH_RI_BANK;
        const int line = (i < IFL_MARKERS ? 1 : 1 + IFL_SHORT_SPAN) + i % IFL_MARKERS;
        const int issue = 4 * ((int32_t)(m[2] - base) - line * IFH_PERIOD) +
            2 * ((int)half + 9) + (residue == 1) - (residue == 2);
        int min_age = -512, max_age = 512;
        if (!new_bank && !excess)
            max_age = -9;
        else if (!new_bank && excess == 3) {
            min_age = -9;
            max_age = 0;
        } else if (new_bank && excess == 4 + (residue == 0)) {
            min_age = 0;
            max_age = 3;
        } else if (new_bank && excess == 3) {
            min_age = 3;
            max_age = 6;
        } else if (new_bank && excess == 1 + (residue == 0)) {
            min_age = 6;
            max_age = 9;
        } else if (new_bank && !excess)
            min_age = 9;
        else
            continue;
        /* This local forecast spans a few dozen enabled lines. A
           one-Count allowance keeps rounding and drift out of setup. */
        if (lo < issue - max_age - 4)
            lo = issue - max_age - 4;
        if (hi > issue - min_age + 4)
            hi = issue - min_age + 4;
    }
    row->schedule_lo = lo;
    row->schedule_hi = hi;
}

static IFL_TEXT void ifl_measure(struct ifl_trial *r, struct ifl_row *broad, struct ift_row *turn,
                                 uint32_t origin, uint32_t ri, bool quiet)
{
    struct ifl_launch *const live = (void *)IFL_LIVE;
    memset(live, 0, sizeof *live);
    live->data = IFL_SENTINEL;
    struct dlh_bus before, after;
    dlh_bus(&before);
    if (!dlh_quiet(&before) || ((before.ri ^ ri) & ~DLH_RI_BANK)) {
        r->flags = DLH_SETUP;
        return;
    }

    const unsigned turn_bytes = 4 * (ift_bank_end - ift_bank_image);
    if (turn) {
        if (!ifl_read_bank(&turn->before.header, turn->before.marker,
                           IFL_GROUPS * IFL_MARKERS, turn_bytes, ri)) {
            r->flags = IFA_INCOMPLETE;
            return;
        }
        ift_predict(turn, origin);
        const uint32_t wait_start = count_now();
        while (count_now() - wait_start < turn->wait_lines * IFH_PERIOD) {}
    }

    /* The last read with bank zero and the rising confirmation bound
       the guard. The pause helper settles and checks its store deadline.
       Use the immediately following horizontal opportunity for the scan. */
    for (;;) {
        ++r->attempts;
        if (refresh_pause_guard(&ifl_armed, &r->guard, true, false))
            break;
        if (r->attempts == 2) {
            r->flags = IFA_INCOMPLETE;
            return;
        }
    }
    r->paused = refresh_read(DLH_RI);
    const unsigned width = r->guard.upper - r->guard.lower;
    const unsigned delay = IFA_IMEM_DISPATCH + (3 - r->phase % 3) % 3;
    uint32_t target = r->guard.lower + IFH_PERIOD + width / 2 - r->offset - delay / 2;
    const unsigned half = r->phase & 1;
    if (turn) {
        uint32_t edge = r->guard.lower + width / 4 + IFH_PERIOD;
        int32_t sub_count = 0;
        if (turn->schedule_lo <= turn->schedule_hi) {
            const uint32_t base = turn->before.header.anchor[0];
            const unsigned lines = (r->guard.upper - base + IFH_PERIOD / 2) / IFH_PERIOD + 1;
            edge = base + lines * IFH_PERIOD;
            sub_count = (turn->schedule_lo + turn->schedule_hi) / 2;
        }
        const int nearest = sub_count - r->offset - 2 * (int)(delay + half) + 2;
        target = edge + nearest / 4 - (nearest % 4 < 0);
    }
    const unsigned residue = (target - origin) % 3;
    const unsigned nudge = (r->phase / 2 + 3 - residue) % 3;
    target += nudge == 2 ? -1 : (int)nudge;
    live->target = target;
    live->half = half;

    bool launched = false;
    if (r->paused != ((ri | DLH_RI_BANK) & ~DLH_RI_ENABLE) ||
        r->guard.written - r->guard.lower >= 560) {
        r->flags = DLH_PHASE;
    } else if (!width || width > 96 || target - count_now() - 160 > IFH_PERIOD) {
        r->flags = IFA_INCOMPLETE;
    } else {
        unsigned (*const launch)(struct ifl_launch *) = (void *)IFL_CODE;
        r->error = launch(live);
        launched = !r->error;
    }
    r->resume_lo = count_now();
    ifl_resume();
    r->resume_hi = count_now();
    r->restored = refresh_read(DLH_RI);

    bool sampled = false;
    if (launched) {
        sampled = turn ? ifl_read_bank(&turn->after, turn->marker, IFL_TURN_GROUPS * IFL_MARKERS, turn_bytes, ri) :
                         ifl_bank_train(&broad->bank, ri);
        if (!sampled)
            r->flags |= IFA_INCOMPLETE;
    }

    r->launch = *live;
    dlh_bus(&after);
    if (!ifa_same_bus(&before, &after) || ((r->restored ^ ri) & ~DLH_RI_BANK) ||
        r->resume_hi - r->guard.opened >= IFH_PERIOD + 512)
        r->flags |= DLH_SETUP;
    if (r->error)
        r->flags |= DLH_PHASE;
    if (launched) {
        const uint32_t tag = ((IFA_RETURN_PC & 0x1ffff000u) >> 4) | 0x80;
        const int elapsed = puc_clocks(live->open, live->close);
        const int entry_excess = (int32_t)(live->entry - target) - (int)((delay + half) / 2);
        const int return_excess = elapsed - (int)(delay + IFA_SHAM_TAIL);
        if (!puc_taps(live->open) || !puc_taps(live->close) || live->open[0] != target ||
            puc_half(live->open) != half || 2 * ((target - origin) % 3) + half != r->phase ||
            live->open[0] - r->guard.written < 224 || elapsed <= 0 ||
            live->entry - live->open[2] > 128 || live->close[0] - live->entry > 128 ||
            (live->tag_before & 0xffffffc0u) != tag || (live->tag_after & 0xffffffc0u) != tag)
            r->flags |= DLH_PHASE;
        if (live->value != IFL_SENTINEL || live->use != IFL_SENTINEL)
            r->flags |= DLH_DATA_ERROR;

        /* Quiet controls place the full path at least 64 Count from
           the raw projected edge. Crossing results never choose a grade. */
        if (quiet) {
            uint32_t period[2];
            const uint32_t end = target + (delay + IFA_SHAM_TAIL + half) / 2 + 3;
            if (!sampled || !ifl_period_bounds(turn ? turn->marker : broad->bank.marker,
                                               (turn ? IFL_TURN_GROUPS - 1 : IFL_GROUPS - 1) * IFL_MARKERS,
                                               period) ||
                !((int32_t)(r->guard.lower + period[0] - end) >= 64 ||
                  (int32_t)(r->guard.upper + period[1] - target) <= -64))
                r->flags |= IFA_INCOMPLETE;
            else if (return_excess || entry_excess)
                r->flags |= DLH_PATH;
        } else if (turn) {
            /* The measured fixed return path cannot gain a CPU clock.
               Retain the full Count half ambiguity and allow publication
               one CPU clock later than the path's elapsed excess. This
               admits the earlier IFL1 stamp-only and return-only arms. */
            const int entry_lo = 2 * entry_excess - (int)((delay + half) & 1);
            if (return_excess < 0 || entry_lo + 1 < 0 || entry_lo > return_excess + 1)
                r->flags |= DLH_PATH;
        }
    }
    /* SPA1's recovery interval keeps successive short pauses separated. */
    while (count_now() - r->resume_hi < TICKS_FROM_MS(45)) {}
}

static IFL_TEXT void si_imem_entry(struct accu_result *result, unsigned profile)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    struct ifl_packet *const p = UncachedAddr(ACCU_SCRATCH(probe_packet));
    const bool turn = profile == IFL_TURN_FORWARD || profile == IFL_TURN_REVERSE;
    const bool reverse = profile == IFL_REVERSE || profile == IFL_TURN_REVERSE;
    const unsigned visits = turn ? IFT_ROWS : IFL_ROWS;
    const unsigned sweep = turn ? IFT_SWEEP : IFL_SWEEP;
    const unsigned stride = turn ? sizeof(struct ift_row) : sizeof(struct ifl_row);
    const unsigned packet_bytes = sizeof *p + visits * stride;
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(probe_packet), packet_bytes);
    memset(p, 0, packet_bytes);
    p->magic = IFL_MAGIC;
    p->version = turn ? 3 : 2;
    p->profile = profile;
    p->stride = stride;
    p->period = IFH_PERIOD;
    p->markers = IFL_MARKERS;
    p->groups = turn ? IFL_TURN_GROUPS : IFL_GROUPS;
    p->span = IFL_SPAN;
    p->worker = PFR_IMEM;
    p->dispatch = IFA_DISPATCH;
    const uint32_t start = count_now();

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_probe_save_video();
    volatile struct pfr_sp_save *const saved = pfr_saved_sp();
    saved->active = false;
    ifl_armed = 0;
    accu_on_cleanup(ifl_cleanup);
    struct accu_result refresh = {0};
    const size_t bytes = 4 * (ifl_image_end - ifl_image);
    const uint32_t *const bank_image = turn ? ift_bank_image : ifl_bank_image;
    const size_t bank_bytes = 4 * ((turn ? ift_bank_end : ifl_bank_end) - bank_image);
    const size_t witness_bytes = 4 * (si_parser_bridge_end - si_parser_bridge_image);
    if (bytes > IFA_CODE_BYTES || bank_bytes > 0x800 || witness_bytes > PRB_CODE_BYTES ||
        !accu_probe_quiet_ntsc_video() || !accu_refresh_begin_horizontal(&refresh, IFA_VI_H_TOTAL) ||
        !accu_refresh_rising_window(&refresh, true, NULL) || !accu_refresh_resume(&refresh)) {
        p->flags = DLH_SETUP;
        goto finish;
    }
    p->horizontal = refresh_read(0xa440001cu);
    p->leap = refresh_read(0xa4400020u);
    p->ri = refresh_read(DLH_RI);
    for (unsigned i = 0; i < WORDS; ++i)
        p->pif[0][i] = pif_ram[i];

    accu_install_code((void *)PRB_CODE, si_parser_bridge_image, witness_bytes);
    prb_group_witness(&p->witness);
    if (p->witness.flags || p->witness.status & (SI_BUSY | SI_ERROR | SI_INTERRUPT) ||
        p->horizontal != IFA_VI_H_TOTAL || p->leap != (IFA_VI_H_TOTAL << 16 | IFA_VI_H_TOTAL)) {
        p->flags = DLH_SETUP;
        goto finish;
    }
    accu_install_code((void *)IFL_CODE, ifl_image, bytes);
    accu_install_code((void *)IFL_BANK_CODE, bank_image, bank_bytes);
    accu_install_code((void *)IFA_DISPATCH, ifa_dispatch, 0x80);
    pfr_install(0, 9);
    const volatile uint32_t *const imem = (void *)PFR_IMEM;
    for (unsigned i = 0; i < 8; ++i)
        saved->words[1][i] = imem[i];
    saved->active = true;
    if (!pfr_install(2, 8)) {
        p->flags = DLH_SETUP;
        goto finish;
    }

    for (unsigned i = 0; i < visits; ++i) {
        const unsigned cell = reverse ? visits - 1 - i : i;
        /* Keep two quiet controls ahead of the focused sweep and two
           behind it in both orders. Offsets in v3 are quarter Count. */
        const unsigned step = turn ? cell - 2 : cell;
        const bool quiet = step >= sweep;
        void *const data = p->rows + p->count++ * stride;
        struct ifl_trial *const row = data;
        struct ift_row *const focused = turn ? data : NULL;
        row->phase = (step & 1) ? 4 : 1;
        if (turn) {
            row->offset = quiet ? (cell < 2 ? 4 * IFT_QUIET : -4 * IFT_QUIET) :
                                  ift_offset[step / (2 * IFT_AGES)];
            focused->wait_lines = quiet ? 0 : ift_lines[step / 2 % IFT_AGES];
        } else {
            row->offset = quiet ? (step < IFL_SWEEP + 2 ? IFL_QUIET : -IFL_QUIET) :
                                  IFL_FIRST + (int)(step / 2);
        }
        ifl_measure(row, turn ? NULL : data, focused, p->witness.origin, p->ri, quiet);
        p->flags |= row->flags;
    }
    for (unsigned i = 0; i < WORDS; ++i) {
        p->pif[1][i] = pif_ram[i];
        if (p->pif[1][i] != p->pif[0][i])
            p->flags |= DLH_DATA_ERROR;
    }
    for (unsigned i = 0; i < 8; ++i)
        if (imem[i] != pfr_workers[8][i])
            p->flags |= DLH_DATA_ERROR;

finish:
    if (!ifa_restore_sp())
        p->flags |= DLH_SETUP;
    accu_refresh_cleanup(&refresh);
    if (refresh.kind == ACCU_DIFFERENT)
        p->flags |= DLH_SETUP;
    p->elapsed = count_now() - start;
    if (p->flags == IFA_INCOMPLETE)
        accu_observe(result, IFA_INCOMPLETE);
    else
        accu_exact(result, p->flags, 0);
    accu_probe_capture(SI_COMPLETION_OWNER, p, sizeof *p + p->count * stride);
}

#undef IFL_TEXT
#undef IFL_RODATA
