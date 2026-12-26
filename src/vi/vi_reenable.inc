#include "vi_reenable_layout.h"

enum { VRQ_MAGIC = 0x56524531 }; /* VRE1 */
enum { VRQ_CPU_ONLY = 0, VRQ_CONTROL_FIRST, VRQ_STOPPED, VRQ_RUNNING };
enum {
    VRQ_PHASES = 6, VRQ_REFERENCE_PAD = 128, VRQ_LATE_PAD = 256, VRQ_LATE_WINDOW = 16,
    VRQ_RESUME_LEAD = 432, VRQ_ALT_LEAD = 656,
};
enum { VRQ_BAD_TRANSITION = 1 << 11, VRQ_OLD_ISSUE = 23, VRQ_ZERO_ISSUE = 30 };
static const uint8_t vrq_alt_lags[] = {0, 4, 8, 12, 16, 20, 28, 40, 120};
enum {
    VRQ_DENSE_ROWS = (VRQ_MAX_LAG + 1) * 2 * VRQ_PHASES,
    VRQ_AGE_ROWS = (VRQ_MAX_LAG / 12 + 1) * 2 * VRQ_PHASES,
    VRQ_ALT_ROWS = (sizeof vrq_alt_lags / sizeof *vrq_alt_lags) * 2 * VRQ_PHASES,
    VRQ_REFERENCES = 24,
    VRQ_ROWS = VRQ_DENSE_ROWS + VRQ_AGE_ROWS + VRQ_ALT_ROWS + VRQ_REFERENCES,
};

struct vrq_live {
    uint32_t origin, phase, target, lag, arm;
    uint32_t offer[6];
    struct vps_read current, control;
    uint32_t port, bank_before[3], bank_after[3];
    struct vps_read late;
    uint32_t late_at;
};
struct vrq_workspace {
    struct vps_workspace stop;
    _Alignas(32) struct vrq_live timed;
};
struct vrq_readback { uint32_t opening, closing, raw, halves; };
struct vrq_row {
    uint32_t edge_lo, edge_hi, disable_close, stopped;
    uint32_t offer[6];
    struct vps_read current;
    struct vrq_readback control;
    struct vi_point late;
    uint32_t flags;
};
struct vrq_packet {
    struct vps_run_header h;
    uint32_t code, read, control;
    struct vrq_row rows[VRQ_ROWS];
};
struct vrq_plan { unsigned arm, phase, age, lag, lead; };

#define VRQ_CODE (ACCU_SCRATCH(yield_dpc_list) + 0x800)
extern const uint32_t vrq_image[], vrq_end[], vrq_enable[], vrq_read[], vrq_control[];

_Static_assert(offsetof(struct vrq_live, origin) == VRQ_ORIGIN &&
               offsetof(struct vrq_live, phase) == VRQ_PHASE &&
               offsetof(struct vrq_live, target) == VRQ_TARGET &&
               offsetof(struct vrq_live, lag) == VRQ_LAG &&
               offsetof(struct vrq_live, arm) == VRQ_ARM &&
               offsetof(struct vrq_live, offer) == VRQ_OFFER &&
               offsetof(struct vrq_live, current) == VRQ_CURRENT &&
               offsetof(struct vrq_live, control) == VRQ_CONTROL &&
               offsetof(struct vrq_live, port) == VRQ_PROBE_PORT &&
               offsetof(struct vrq_live, bank_before) == VRQ_BANK_BEFORE &&
               offsetof(struct vrq_live, bank_after) == VRQ_BANK_AFTER &&
               offsetof(struct vrq_live, late) == VRQ_LATE &&
               offsetof(struct vrq_live, late_at) == VRQ_LATE_AT &&
               offsetof(struct vrq_workspace, timed) == VRQ_TIMED_WORK &&
               sizeof(struct vrq_workspace) <= VPS_STACK_TOP - 80 &&
               VRQ_STACK_BASE >= VPS_STACK_TOP && VRQ_STACK_BASE + 80 <= ACCU_cache_pressure_live_BYTES &&
               sizeof(struct vrq_row) == 100 &&
               sizeof(struct vrq_packet) + 64 <= ACCU_probe_packet_BYTES,
               "VI reenable workspace, stack and capture");
ACCU_SCRATCH_BEFORE(cache_pressure_code, yield_dpc_list);
ACCU_SCRATCH_BEFORE(cache_pressure_live, yield_dpc_list);

static struct vrq_plan vrq_plan_at(unsigned index)
{
    /* Half of the stopped and running references precede the sweep.
       The other half uses the opposite side of the old-line edge. */
    if (index < VRQ_REFERENCES / 2 || index >= VRQ_ROWS - VRQ_REFERENCES / 2) {
        const bool late = index >= VRQ_ROWS - VRQ_REFERENCES / 2;
        const unsigned j = late ? index - (VRQ_ROWS - VRQ_REFERENCES / 2) : index;
        return (struct vrq_plan){VRQ_STOPPED + (j / 3) % 2, 2 * (j % 3) + late,
                                 j / 6 ? 960 : VPS_EARLY_AGE, late, 0};
    }
    const unsigned i = index - VRQ_REFERENCES / 2;
    const unsigned phase = i / 2 % VRQ_PHASES;
    const unsigned arm = i % 2;
    const unsigned step = i / (2 * VRQ_PHASES);
    const unsigned dense = VRQ_DENSE_ROWS / (2 * VRQ_PHASES);
    const unsigned age_steps = VRQ_AGE_ROWS / (2 * VRQ_PHASES);
    if (step < dense)
        return (struct vrq_plan){arm, phase, VPS_EARLY_AGE, step, VRQ_RESUME_LEAD};
    if (step < dense + age_steps)
        return (struct vrq_plan){arm, phase, 960, (step - dense) * 12, VRQ_RESUME_LEAD};
    return (struct vrq_plan){arm, phase, VPS_EARLY_AGE, vrq_alt_lags[step - dense - age_steps], VRQ_ALT_LEAD};
}

static int vrq_age(const uint32_t s[6], bool close, uint32_t origin)
{
    const unsigned i = close ? 3 : 2;
    const unsigned half = close ? s[4] - s[3] - 1 : s[1] - s[0] - 1;
    return 2 * (int32_t)(s[i] - origin) + (int)half;
}

enum { VRQ_VI_BASE = 0xa4400000u, VRQ_RI_BASE = 0xa4700000u };

struct vrq_aux {
    uintptr_t port;
    struct vps_write disable;
    uint32_t bank_before[3], bank_after[3];
};

static void vrq_prepare(struct vrq_workspace *work, const struct vrq_plan *plan,
                        const struct vps_run_header *h, uintptr_t port, uint32_t late_at)
{
    *work = (struct vrq_workspace){
        .stop.first = {.origin = h->origin, .phase = plan->phase, .age = plan->age,
                       .ports = {VPS_REG(CURRENT), 0}},
        .timed = {.origin = h->origin, .phase = plan->phase, .target = vps_period(h) - plan->lead,
                  .lag = plan->lag, .arm = plan->arm, .port = port, .late_at = late_at},
    };
}

static unsigned vrq_visit(struct vrq_row *row, const struct vrq_plan *plan, const struct vps_run_header *h,
                          struct vrq_aux *aux)
{
    const unsigned period = vps_period(h);
    const bool reference = plan->arm >= VRQ_STOPPED;
    struct vps_live stopped;
    struct vrq_workspace *const work = VPS_WORK;
    struct vrq_live *const live = &work->timed;
    if (reference) {
        stopped = (struct vps_live){
            .origin = h->origin, .phase = plan->phase, .age = plan->age,
            .ports = {VPS_REG(CURRENT), 0}, .mode = plan->arm == VRQ_RUNNING ? 2 : 0,
            .read_at = plan->lag ? period + VRQ_REFERENCE_PAD : period - VRQ_REFERENCE_PAD,
        };
        if (!vps_run(&stopped, NULL, 0, NULL))
            return RESTART_NO_START;
    } else {
        if (!aux)
            vrq_prepare(work, plan, h, VRQ_VI_BASE, period + VRQ_LATE_PAD);
        typedef unsigned (*worker)(struct vrq_workspace *, void *, void *);
        if (((worker)VRQ_CODE)(work, VRQ_CODE, VPS_CODE))
            return RESTART_NO_START;
        stopped = work->stop.first;
    }
    if (aux) {
        aux->disable = stopped.write;
        if (aux->port != VRQ_VI_BASE)
            memcpy(aux->bank_before, live->bank_before, sizeof aux->bank_before);
        if (aux->port == VRQ_RI_BASE)
            memcpy(aux->bank_after, live->bank_after, sizeof aux->bank_after);
    }
    row->edge_lo = stopped.edge.before.lo;
    row->edge_hi = stopped.edge.after.hi;
    row->disable_close = stopped.write.close;
    row->stopped = stopped.read[0].value;

    unsigned flags = vps_check_open(&stopped);
    if (reference) {
        row->current = stopped.read[0];
        if (plan->arm == VRQ_STOPPED)
            vi_write_index(CONTROL, 2);
        const unsigned expected = plan->lag ? (plan->arm == VRQ_RUNNING ? PUB_START + 2 : 0) : PUB_START;
        if (line(row->current.value) != expected)
            flags |= VPS_BAD_REFERENCE;
        return flags;
    }

    const uint32_t target = row->edge_hi + period - plan->lead;
    for (unsigned i = 0; i < 6; ++i)
        row->offer[i] = live->offer[i];
    row->current = live->current;
    const struct vps_read *const ctrl = &live->control;
    uint32_t clocks;
    if (!accu_count_phase_cycles(row->offer, &clocks) ||
        !accu_count_phase_cycles(row->current.stamp, &clocks) ||
        !accu_count_phase_cycles(ctrl->stamp, &clocks))
        flags |= VPS_BAD_SAMPLE;
    const int opening = vrq_age(row->current.stamp, false, row->offer[2]) -
                        vrq_age(row->offer, false, row->offer[2]);
    const struct vps_read *const first = plan->arm == VRQ_CPU_ONLY ? &row->current : ctrl;
    const struct vps_read *const second = plan->arm == VRQ_CPU_ONLY ? ctrl : &row->current;
    if (vrq_age(first->stamp, false, row->offer[2]) <= vrq_age(row->offer, true, row->offer[2]) ||
        vrq_age(second->stamp, false, row->offer[2]) <= vrq_age(first->stamp, true, row->offer[2]) ||
        (plan->arm == VRQ_CPU_ONLY &&
         ((!plan->lag && opening > VRQ_OLD_ISSUE) || (plan->lag == VRQ_MAX_LAG && opening < VRQ_ZERO_ISSUE))))
        flags |= VPS_BAD_SAMPLE;
    row->control = (struct vrq_readback){ctrl->stamp[2], ctrl->stamp[3], ctrl->value,
                                         (ctrl->stamp[1] - ctrl->stamp[0] - 1) |
                                         (ctrl->stamp[4] - ctrl->stamp[3] - 1) << 1};

    row->late = vps_point(&live->late, 0);
    const unsigned offer_half = row->offer[1] - row->offer[0] - 1;
    const unsigned offer_phase = (2 * ((row->offer[2] - h->origin) % 3) + offer_half) % VRQ_PHASES;
    if (row->offer[0] - target > 48 ||
        offer_phase != (plan->phase + 8) % VRQ_PHASES)
        flags |= VPS_BAD_PHASE;
    const bool current = !aux || aux->port == VRQ_VI_BASE;
    const uint32_t late_deadline = aux ? target + VRQ_LATE_AGE : row->edge_hi + period + VRQ_LATE_PAD;
    const unsigned late_window = aux ? 24 : VRQ_LATE_WINDOW;
    if (line(row->stopped) != PUB_START || row->control.raw != 2 ||
        (current && line(row->current.value) != PUB_START && line(row->current.value) != 0) ||
        !accu_count_phase_cycles(live->late.stamp, &clocks) || line(row->late.current) != 0 ||
        row->late.lo - late_deadline > late_window ||
        row->late.hi - row->offer[2] >= period - 96)
        flags |= VPS_BAD_CUTOFF;
    /* Separated issue cuts in both reciprocal console orders. Keep
       the raw edge samples, whose register response can span the
       publication transition, out of this timing verdict. */
    if (current && ((plan->arm == VRQ_CPU_ONLY && opening <= VRQ_OLD_ISSUE &&
                     line(row->current.value) != PUB_START) ||
                    (opening >= VRQ_ZERO_ISSUE && line(row->current.value) != 0)))
        flags |= VRQ_BAD_TRANSITION;
    return flags;
}

static void vrq_score_headroom(struct vrq_packet *p, bool reverse)
{
    const int period = vps_period(&p->h);
    struct vps_cutoff stopped = {INT32_MIN, INT32_MAX};
    for (unsigned i = 0; i < p->h.count; ++i) {
        const struct vrq_row *const row = &p->rows[i];
        if (vrq_plan_at(reverse ? VRQ_ROWS - 1 - i : i).arm != VRQ_STOPPED || row->flags)
            continue;
        const int open = row->current.stamp[2] - row->edge_hi;
        const int close = row->current.stamp[3] - row->edge_lo;
        if (line(row->current.value) == PUB_START && open > stopped.old)
            stopped.old = open;
        if (line(row->current.value) == 0 && close < stopped.zero)
            stopped.zero = close;
    }
    if (stopped.old < period - 2 * VRQ_REFERENCE_PAD || stopped.zero > period + 2 * VRQ_REFERENCE_PAD ||
        stopped.old > stopped.zero) {
        p->h.flags |= VPS_BAD_REFERENCE;
        return;
    }
    for (unsigned i = 0; i < p->h.count; ++i) {
        struct vrq_row *const row = &p->rows[i];
        if (vrq_plan_at(reverse ? VRQ_ROWS - 1 - i : i).arm >= VRQ_STOPPED || !row->offer[2])
            continue;
        const int close = row->current.stamp[3] - row->edge_lo;
        const int later = row->late.lo - row->edge_hi;
        if (close >= stopped.old - VPS_RAPID_GUARD || later <= stopped.zero + VPS_RAPID_GUARD) {
            row->flags |= VPS_BAD_REFERENCE;
            p->h.flags |= VPS_BAD_REFERENCE;
        }
    }
}

static void vrq_experiment(struct accu_result *result, unsigned profile)
{
    struct vrq_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    struct vps_run_header *const h = &p->h;
    *h = (struct vps_run_header){.magic = VRQ_MAGIC, .version = 1, .stride = sizeof(struct vrq_row),
                                 .elapsed = TICKS_READ()};
    p->code = (uintptr_t)VRQ_CODE;
    p->read = p->code + (vrq_read - vrq_image) * 4;
    p->control = p->code + (vrq_control - vrq_image) * 4;
    const size_t bytes = (vrq_end - vrq_image) * sizeof(*vrq_image);
    /* A 16 KiB direct-mapped I-cache holds both copied bodies through
       the disable, return into the warmed caller, and reenabling. */
    const size_t stop_bytes = (vps_end - vps_image) * sizeof(*vps_image);
    const uintptr_t stop_index = (uintptr_t)VPS_CODE & 0x3fff, offer_index = p->code & 0x3fff;
    if (bytes > ACCU_yield_dpc_list_BYTES - 0x800 || stop_index + stop_bytes > offer_index ||
        offer_index + bytes > 0x4000 || !vps_install(h, profile)) {
        h->flags = BAD_CONFIG;
    } else {
        h->on = p->code + (vrq_enable - vrq_image) * 4;
        accu_install_code(VRQ_CODE, vrq_image, bytes);
        vps_video(h, 0);
        const bool reverse = !(profile & 1);
        for (unsigned i = 0; i < VRQ_ROWS; ++i) {
            const struct vrq_plan plan = vrq_plan_at(reverse ? VRQ_ROWS - 1 - i : i);
            struct vrq_row *const row = &p->rows[h->count++];
            *row = (struct vrq_row){0};
            row->flags = vrq_visit(row, &plan, h, NULL);
            h->flags |= row->flags;
            if (row->flags & RESTART_NO_START)
                break;
        }
        vrq_score_headroom(p, reverse);
    }
    restore();
    snapshot(h->restored);
    if (!same_mode(h->saved, h->restored))
        h->flags |= BAD_RESTORE;
    h->elapsed = TICKS_READ() - h->elapsed;
    accu_probe_capture(VI_PUBLICATION_WITNESS, p, offsetof(struct vrq_packet, rows) + h->count * sizeof(p->rows[0]));
    accu_exact(result, h->flags, 0);
}
