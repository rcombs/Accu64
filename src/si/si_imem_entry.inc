#include "refresh_pause.h"

#define IFL_TEXT __attribute__((noipa, section(".text.accu64.after_scopes.final.481.si_imem_entry")))

/* IFL1 searches the worker's opening without issuing any PIF read.
   The independent BANK markers locate the opportunity after the visit. */
enum {
    IFL_MAGIC = 0x49464c31, IFL_FIRST = -56, IFL_LAST = 8,
    IFL_SWEEP = 2 * (IFL_LAST - IFL_FIRST + 1), IFL_ROWS = IFL_SWEEP + 4,
    IFL_SENTINEL = 0x13579bdf, IFL_QUIET = 144,
};

struct ifl_launch {
    uint32_t target, half, data, entry, use, value, open[3], close[3];
    uint32_t tag_before, tag_after, padding[2];
};

struct ifl_row {
    int32_t offset;
    uint32_t phase, flags, error, attempts;
    struct refresh_pause guard;
    uint32_t paused, resume_lo, resume_hi, restored;
    struct ifl_launch launch;
    struct ifl_bank_train bank;
};

struct ifl_packet {
    uint32_t magic, version, profile, stride, count, flags, horizontal, leap;
    uint32_t ri, period, markers, groups, span, elapsed, worker, dispatch;
    uint32_t pif[2][WORDS];
    struct prb_group witness;
    struct ifl_row row[IFL_ROWS];
};

extern const uint32_t ifl_image[], ifl_image_end[];

_Static_assert(offsetof(struct ifl_launch, entry) == IFL_ENTRY &&
               offsetof(struct ifl_launch, open) == IFL_OPEN &&
               offsetof(struct ifl_launch, close) == IFL_CLOSE &&
               offsetof(struct ifl_launch, tag_after) == IFL_TAG_AFTER &&
               sizeof(struct ifl_launch) == IFL_LIVE_BYTES &&
               offsetof(struct ifl_row, bank) + offsetof(struct ifl_bank_train, marker) == 140 &&
               IFL_LIVE + IFL_LIVE_BYTES <= IFL_CODE &&
               IFL_BANK_CODE + 0x800 <= IFA_DISPATCH &&
               sizeof(struct ifl_packet) + sizeof(struct pfr_sp_save) <= ACCU_probe_packet_BYTES,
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

static IFL_TEXT bool ifl_period_bounds(const struct ifl_bank_train *bank, uint32_t period[2])
{
    if (bank->count != IFL_GROUPS * IFL_MARKERS)
        return false;
    for (unsigned i = 0; i < IFL_MARKERS; ++i) {
        const uint32_t *const near = bank->marker[i];
        const uint32_t *const far = bank->marker[IFL_MARKERS + i];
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

static IFL_TEXT void ifl_measure(struct ifl_row *r, uint32_t origin, uint32_t ri, bool quiet)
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

    if (launched && !ifl_bank_train(&r->bank, ri))
        r->flags |= IFA_INCOMPLETE;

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
            if (!ifl_period_bounds(&r->bank, period) ||
                !((int32_t)(r->guard.lower + period[0] - end) >= 64 ||
                  (int32_t)(r->guard.upper + period[1] - target) <= -64))
                r->flags |= IFA_INCOMPLETE;
            else if (elapsed != (int)(delay + IFA_SHAM_TAIL) || live->entry - target != (delay + half) / 2)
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
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(probe_packet), sizeof *p);
    memset(p, 0, sizeof *p);
    p->magic = IFL_MAGIC;
    p->version = 2;
    p->profile = profile;
    p->stride = sizeof(struct ifl_row);
    p->period = IFH_PERIOD;
    p->markers = IFL_MARKERS;
    p->groups = IFL_GROUPS;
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
    const size_t bank_bytes = 4 * (ifl_bank_end - ifl_bank_image);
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
    accu_install_code((void *)IFL_BANK_CODE, ifl_bank_image, bank_bytes);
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

    for (unsigned i = 0; i < IFL_ROWS; ++i) {
        const unsigned cell = profile == IFL_REVERSE ? IFL_ROWS - 1 - i : i;
        const bool quiet = cell >= IFL_SWEEP;
        struct ifl_row *const row = &p->row[p->count++];
        row->phase = (cell & 1) ? 4 : 1;
        row->offset = quiet ? (cell == IFL_SWEEP || cell == IFL_SWEEP + 1 ? IFL_QUIET : -IFL_QUIET) :
            IFL_FIRST + (int)(cell / 2);
        ifl_measure(row, p->witness.origin, p->ri, quiet);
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
    accu_probe_capture(SI_COMPLETION_OWNER, p, offsetof(struct ifl_packet, row) + p->count * sizeof *p->row);
}

#undef IFL_TEXT
