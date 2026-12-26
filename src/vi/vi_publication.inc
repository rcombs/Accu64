#include "cpu/count_phase.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp/rdp_test.h"
#include "scratch_code.h"
#include "test_policy.h"
#include "vi_publication_layout.h"

enum { VPS_MAGIC = 0x56505331, VPD_MAGIC = 0x56504431, VPS_VERSION = 4 };
enum { VPS_COMPACT, VPS_2047_FORWARD, VPS_2047_REVERSE, VPS_3093_FORWARD, VPS_3093_REVERSE,
       VRQ_2047_FORWARD, VRQ_2047_REVERSE, VRQ_3093_FORWARD, VRQ_3093_REVERSE,
       VRS_2047_FORWARD, VRS_2047_REVERSE, VRS_3093_FORWARD, VRS_3093_REVERSE };
enum { VPS_ALONE, VPS_CURRENT_CONTROL, VPS_CONTROL_CURRENT, VPS_SYNC, VPS_DELAYED,
       VPS_IMMEDIATE, VPS_STOPPED = VPS_IMMEDIATE, VPS_RUNNING, VPS_ON_FIRST, VPS_ON_LATE,
       VPS_RAPID, VPS_RAPID_CONTROL };
enum { VPS_BAD_PHASE = 128, VPS_BAD_SAMPLE = 256, VPS_BAD_CUTOFF = 512, VPS_BAD_REFERENCE = 1024 };
enum { VPS_EARLY_AGE = 64, VPS_IRQ_PARK = 1023, VPS_RAPID_CUT = -352, VPS_LONG_CUT = -416, VPS_RAPID_GUARD = 32 };

struct vps_read { uint32_t stamp[6], value; };
struct vps_write { uint32_t stamp[3], close; };
struct vps_live {
    uint32_t origin, phase, age, read_at, ports[2], serial, mode;
    struct vi_transition edge;
    struct vps_write write;
    struct vps_read read[2];
};
struct vps_followup {
    uint32_t target, enable;
    struct vps_write write;
    struct vps_read read;
    uint32_t delay;
};
struct vps_restart_reads {
    struct vps_read middle, second;
};
struct vps_workspace {
    struct vps_live first;
    uint32_t resume_at;
    struct vps_followup resume;
    struct vps_read prior;
    uint32_t rapid;
    struct vps_restart_reads taps;
};
struct vps_run_header {
    uint32_t magic, version, profile, stride, count, flags, origin, elapsed;
    uint32_t code, off, first, on, horizontal;
    uint32_t saved[VI_REGS], armed[PUB_MODES][VI_REGS], restored[VI_REGS];
};
struct vps_visit {
    uint32_t kind, window, flags, boundary;
    int32_t cut;
    struct vps_live first;
    struct vps_followup prior, resume, late;
};
struct vps_compact_restart {
    struct vps_visit visit;
    struct vps_restart_reads taps;
};
struct vps_cutoff {
    int32_t old, zero;
};

static const int16_t vps_cuts[] = {-160, -64, -56, -48, -40, -32, -24, -16, -8, 0, 64, 160};
static const uint16_t vps_stop_ages[] = {VPS_EARLY_AGE, 448, 960, 1456};
enum { VPS_ADJACENT_CELLS = VPS_IMMEDIATE + (VPS_RAPID - VPS_IMMEDIATE) * 2 * (sizeof vps_cuts / sizeof *vps_cuts),
       VPS_CELL_COUNT = VPS_ADJACENT_CELLS + 2,
       VPS_GEOMETRIES = PUB_MODES * (sizeof vps_stop_ages / sizeof *vps_stop_ages),
       VPS_RAPID_ROWS = 2 * VPS_GEOMETRIES, VPS_SCOPE_ROWS = VPS_GEOMETRIES * VPS_CELL_COUNT };
struct vps_packet {
    struct vps_run_header h;
    struct vps_visit rows[VPS_SCOPE_ROWS];
    struct vps_restart_reads rapid[VPS_RAPID_ROWS];
};

#define VPS_REG(reg) (VI_BASE + 4 * (reg))
#define VPS_CODE ACCU_SCRATCH(cache_pressure_code)
#define VPS_WORK ((void *)ACCU_SCRATCH(cache_pressure_live))

_Static_assert(sizeof(struct vps_live) == 128 && sizeof(struct vps_followup) == 56 &&
               offsetof(struct vps_live, edge) == VPS_EDGE && offsetof(struct vps_live, write) == VPS_WRITE &&
               offsetof(struct vps_live, read[0]) == VPS_FIRST && offsetof(struct vps_live, read[1]) == VPS_SECOND &&
               offsetof(struct vps_followup, write) == VPS_FOLLOW_WRITE &&
               offsetof(struct vps_followup, read) == VPS_FOLLOW_READ &&
               offsetof(struct vps_followup, delay) == VPS_FOLLOW_DELAY &&
               sizeof(struct vps_followup) == VPS_FOLLOW_PRIOR &&
               offsetof(struct vps_workspace, resume_at) == VPS_RESUME_AT &&
               offsetof(struct vps_workspace, resume) == VPS_RESUME &&
               offsetof(struct vps_workspace, prior) == VPS_RESUME + VPS_FOLLOW_PRIOR &&
               offsetof(struct vps_workspace, rapid) == VPS_RESUME + VPS_FOLLOW_RAPID &&
               offsetof(struct vps_workspace, taps.middle) == VPS_RESUME + VPS_FOLLOW_MIDDLE &&
               offsetof(struct vps_workspace, taps.second) == VPS_RESUME + VPS_FOLLOW_SECOND &&
               sizeof(struct vps_packet) + 64 <= ACCU_probe_packet_BYTES &&
               VPS_STACK_TOP <= ACCU_cache_pressure_live_BYTES && VPS_STACK_TOP - 80 >= sizeof(struct vps_workspace),
               "VI publication capture and fixed stack");
ACCU_SCRATCH_BEFORE(vi_setup_scanout, cache_pressure_code);
ACCU_SCRATCH_BEFORE(vi_setup_scanout, cache_pressure_live);

extern const uint32_t vps_image[], vps_end[], vps_follow[], vps_off[], vps_first[], vps_on[];

static const struct accu_parameter_range publication_ranges[] = {
    {VPS_2047_FORWARD, VPS_2047_FORWARD, 1, "H_SYNC 2047 publication"},
    {VPS_2047_REVERSE, VPS_2047_REVERSE, 1, "H_SYNC 2047 publication, reverse"},
    {VPS_3093_FORWARD, VPS_3093_FORWARD, 1, "H_SYNC 3093 publication"},
    {VPS_3093_REVERSE, VPS_3093_REVERSE, 1, "H_SYNC 3093 publication, reverse"},
    {VRQ_2047_FORWARD, VRQ_2047_FORWARD, 1, "H_SYNC 2047 early reenable cutoff"},
    {VRQ_2047_REVERSE, VRQ_2047_REVERSE, 1, "H_SYNC 2047 early reenable cutoff, reverse"},
    {VRQ_3093_FORWARD, VRQ_3093_FORWARD, 1, "H_SYNC 3093 early reenable cutoff"},
    {VRQ_3093_REVERSE, VRQ_3093_REVERSE, 1, "H_SYNC 3093 early reenable cutoff, reverse"},
    {VRS_2047_FORWARD, VRS_2047_REVERSE, 1, "H_SYNC 2047 restart strobe phases"},
    {VRS_3093_FORWARD, VRS_3093_REVERSE, 1, "H_SYNC 3093 restart strobe phases"},
};
static const struct accu_parameters publication_parameters = {
    .ranges = publication_ranges, .range_count = sizeof publication_ranges / sizeof *publication_ranges,
};
const struct accu_test_meta accu_meta_vi_publication = {.parameters = &publication_parameters};

static bool vps_install(struct vps_run_header *h, unsigned profile)
{
    h->profile = profile;
    h->horizontal = (profile == VPS_3093_FORWARD || profile == VPS_3093_REVERSE ||
                     profile == VRQ_3093_FORWARD || profile == VRQ_3093_REVERSE ||
                     profile >= VRS_3093_FORWARD) ? LINE : PUB_LINE;
    snapshot(h->saved);
    if (h->saved[CONTROL] & 3u)
        return false;
    saved_mode = h->saved;
    accu_on_cleanup(restore);
    const size_t bytes = (vps_end - vps_image) * sizeof(*vps_image);
    if (bytes > ACCU_cache_pressure_code_BYTES ||
        !accu_probe_quiet_ntsc_video() || !accu_rdp_entry_phase(&h->origin))
        return false;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_install_code(VPS_CODE, vps_image, bytes);
    h->code = (uintptr_t)VPS_CODE;
    h->off = h->code + (vps_off - vps_image) * 4;
    h->first = h->code + (vps_first - vps_image) * 4;
    h->on = h->code + (vps_on - vps_image) * 4;
    for (unsigned p = 0; p < PIXELS_WIDE * PIXELS_TALL; ++p)
        scanout[p] = 0x0021;
    data_cache_hit_writeback(scanout, PIXELS_WIDE * PIXELS_TALL * sizeof *scanout);
    return true;
}

static void vps_video(struct vps_run_header *h, unsigned window)
{
    const unsigned horizontal = h->horizontal;
    const uint32_t mode[VI_REGS] = {
        2, (uintptr_t)scanout & 0x007fffffu, PIXELS_WIDE, VPS_IRQ_PARK, 0, 0x03e52239,
        FIELD, horizontal, (horizontal << 16) | horizontal,
        window ? H_WINDOW : 0, window ? V_WINDOW : 0, 0x000e0204, 0x100, 0x400,
    };
    accu_vi_stop_scanout();
    for (unsigned r = 1; r < VI_REGS; ++r)
        if (r != CURRENT)
            vi_write_index(r, mode[r]);
    vi_write_index(CONTROL, mode[CONTROL]);
    snapshot(h->armed[window]);
    if (!same_mode(mode, h->armed[window]))
        h->flags |= BAD_CONFIG;
}

static bool vps_run(struct vps_live *r, struct vps_visit *v, uint32_t resume_at,
                    struct vps_restart_reads *taps)
{
    struct vps_workspace *const live = VPS_WORK;
    *live = (struct vps_workspace){.first = *r, .resume_at = resume_at,
                                    .resume.delay = v && v->kind == VPS_ON_LATE ? 192 : 0,
                                    .rapid = taps ? (v->kind == VPS_RAPID_CONTROL ? 2 : 1) : 0};
    typedef unsigned (*worker)(struct vps_workspace *, void *);
    const unsigned failed = ((worker)VPS_CODE)(live, VPS_CODE);
    *r = live->first;
    if (resume_at) {
        v->resume = live->resume;
        v->prior.target = live->resume.target - VPS_FOLLOW_LEAD;
        v->prior.read = live->prior;
        if (taps)
            *taps = live->taps;
    }
    return !failed;
}

static void vps_wait_read(struct vps_followup *r, uint32_t target)
{
    struct vps_followup *const live = VPS_WORK;
    *live = (struct vps_followup){.target = target};
    typedef void (*worker)(struct vps_followup *, void *);
    ((worker)((uintptr_t)VPS_CODE + (vps_follow - vps_image) * 4))(live, VPS_CODE);
    *r = *live;
}

static unsigned vps_check_open(const struct vps_live *r)
{
    const struct vi_transition *const edge = &r->edge;
    const unsigned span = edge->after.hi - edge->before.lo;
    if (line(edge->before.current) != 54 || line(edge->after.current) != PUB_START ||
        span < 1 || span > 96 || r->write.stamp[0] - edge->after.hi < r->age ||
        r->write.close - edge->after.hi > r->age + 96)
        return RESTART_NO_START;
    const uint32_t *const s = r->write.stamp;
    const unsigned half = s[1] - s[0] - 1;
    if (half > 1 || s[2] - s[0] != 4 || (2 * ((s[0] - r->origin) % 3) + half) % 6 != r->phase)
        return VPS_BAD_PHASE;
    uint32_t clocks;
    if (!accu_count_phase_cycles(r->read[0].stamp, &clocks) ||
        (r->ports[1] && !accu_count_phase_cycles(r->read[1].stamp, &clocks)) ||
        (r->read_at && r->read[0].stamp[2] - edge->after.hi - r->read_at > 24))
        return VPS_BAD_SAMPLE;
    return 0;
}

static struct vi_point vps_point(const struct vps_read *r, uint32_t epoch)
{
    return (struct vi_point){r->stamp[2] - epoch, r->stamp[3] - epoch, r->value};
}

static unsigned vps_period(const struct vps_run_header *h)
{
    return h->horizontal == PUB_LINE ? 1972 : 2979;
}

/* Each entire MMIO read lies between these beam-relative endpoints.
   The true 54-to-56 transition lies between the last 54 and first 56. */
static int32_t vps_open_age(const struct vps_live *r, const struct vps_read *read)
{
    return (int32_t)(read->stamp[2] - r->edge.after.hi);
}

static int32_t vps_close_age(const struct vps_live *r, const struct vps_read *read)
{
    return (int32_t)(read->stamp[3] - r->edge.before.lo);
}

/* The active 54-to-56 bracket supplies the phase. Thick bounds retain
   the returned value for samples spanning a possible publication edge. */
static unsigned vps_classify(const struct vps_live *r, const struct vps_read *read,
                             unsigned boundary, unsigned old, unsigned next)
{
    const uint32_t value = line(read->value);
    const int32_t early = vps_open_age(r, read);
    const int32_t late = vps_close_age(r, read);
    if (value != old && value != next)
        return VPS_BAD_SAMPLE;
    if ((late < (int)boundary - 16 && value != old) || (early > (int)boundary + 16 && value != next))
        return VPS_BAD_CUTOFF;
    return 0;
}

static unsigned vps_visit(struct vps_visit *v, unsigned period, struct vps_restart_reads *taps)
{
    struct vps_live *const r = &v->first;
    const bool restart = v->kind >= VPS_ON_FIRST;
    const uint32_t resume_at = restart ? v->boundary * period + v->cut : 0;
    if (!vps_run(r, v, resume_at, taps))
        return RESTART_NO_START;
    const uint32_t edge = r->edge.after.hi;
    if (restart) {
        vps_wait_read(&v->late, edge + resume_at + 512);
    } else {
        vps_wait_read(&v->late, edge + 2 * period + 256);
        if (v->kind != VPS_RUNNING)
            vi_write_index(CONTROL, 2);
    }

    unsigned flags = vps_check_open(r);
    uint32_t clocks;
    if (!accu_count_phase_cycles(v->late.read.stamp, &clocks))
        flags |= VPS_BAD_SAMPLE;
    if (v->kind == VPS_RUNNING) {
        const unsigned old = PUB_START + 2 * (v->boundary - 1);
        flags |= vps_classify(r, &r->read[0], v->boundary * period, old, old + 2);
        if (line(v->late.read.value) != 60)
            flags |= VPS_BAD_SAMPLE;
        return flags;
    }
    for (unsigned i = 0; i < 2 && r->ports[i]; ++i) {
        if (r->ports[i] == VPS_REG(CURRENT))
            flags |= vps_classify(r, &r->read[i], period, PUB_START, 0);
        else if (r->read[i].value)
            flags |= VPS_BAD_SAMPLE;
    }
    if (line(v->late.read.value))
        flags |= VPS_BAD_CUTOFF;
    if (restart) {
        flags |= vps_classify(r, &v->prior.read, period, PUB_START, 0);
        if (!accu_count_phase_cycles(v->prior.read.stamp, &clocks) ||
            !accu_count_phase_cycles(v->resume.read.stamp, &clocks) ||
            v->prior.read.stamp[2] - v->prior.target > 16 ||
            v->resume.write.stamp[2] - v->resume.target > 16 ||
            (v->kind != VPS_RAPID_CONTROL && line(v->resume.read.value) &&
             (v->kind == VPS_ON_LATE || line(v->resume.read.value) != PUB_START ||
              !line(v->prior.read.value))))
            flags |= VPS_BAD_SAMPLE;
    }
    return flags;
}

static unsigned vps_check_rapid(const struct vps_visit *v, const struct vps_restart_reads *taps,
                                struct vps_cutoff cutoff, unsigned period)
{
    const struct vps_live *const r = &v->first;
    const uint32_t write = v->resume.write.close;
    uint32_t clocks;
    /* SGI rcp.h, VI_CONTROL_REG and VI_CURRENT_REG: pixel type 2
       enables 16-bit scanout, and CURRENT reports the half-line.
       The restart can clear CURRENT before a stopped-only line would
       expire. Check that transition separately from the last zero,
       which is observed within the first new line. */
    if (!accu_count_phase_cycles(taps->middle.stamp, &clocks) ||
        !accu_count_phase_cycles(taps->second.stamp, &clocks) ||
        taps->middle.stamp[2] - write - VPS_MIDDLE_AGE > 24 ||
        taps->second.stamp[2] - write - VPS_SECOND_AGE > 24 ||
        (int32_t)(taps->middle.stamp[2] - v->resume.read.stamp[3]) <= 0 ||
        (int32_t)(taps->second.stamp[2] - taps->middle.stamp[3]) <= 0 ||
        v->late.read.stamp[3] - v->resume.write.stamp[2] >= period - 96)
        return VPS_BAD_SAMPLE;
    if (vps_close_age(r, &v->prior.read) >= cutoff.old - VPS_RAPID_GUARD ||
        vps_close_age(r, &taps->second) >= cutoff.old - VPS_RAPID_GUARD ||
        vps_open_age(r, &v->late.read) <= cutoff.zero + VPS_RAPID_GUARD)
        return VPS_BAD_REFERENCE;
    const bool control_first = v->kind == VPS_RAPID_CONTROL;
    const uint32_t control = control_first ? v->resume.read.value : taps->middle.value;
    const unsigned current = line(control_first ? taps->middle.value : v->resume.read.value);
    /* The middle CURRENT visit brackets how quickly restart clears the
       old value. Only the immediate and later guarded cuts score its
       publication state. */
    const bool valid_current = current == PUB_START || (control_first && current == 0);
    return line(v->prior.read.value) == PUB_START && valid_current &&
           control == 2 && line(taps->second.value) == 0 &&
           line(v->late.read.value) == 0 ? 0 : VPS_BAD_CUTOFF;
}

static void vps_score_restarts(struct vps_packet *p)
{
    const unsigned period = vps_period(&p->h);
    struct vps_cutoff limit[PUB_MODES] = {{0, INT32_MAX}, {0, INT32_MAX}};
    for (unsigned i = 0; i < p->h.count; ++i) {
        const struct vps_visit *const v = &p->rows[i];
        const struct vps_live *const r = &v->first;
        if (v->kind != VPS_STOPPED || v->boundary != 1 || v->flags || r->age == vps_stop_ages[3])
            continue;
        const struct vps_read *const s = &r->read[0];
        struct vps_cutoff *const c = &limit[v->window];
        if (line(s->value) == PUB_START && vps_open_age(r, s) > c->old)
            c->old = vps_open_age(r, s);
        if (line(s->value) == 0 && vps_close_age(r, s) < c->zero)
            c->zero = vps_close_age(r, s);
    }
    for (unsigned window = 0; window < PUB_MODES; ++window) {
        const struct vps_cutoff c = limit[window];
        if (c.old < (int)period - 96 || c.zero > (int)period + 96 || c.old > c.zero) {
            p->h.flags |= VPS_BAD_REFERENCE;
            return;
        }
    }
    unsigned rapid = 0;
    for (unsigned i = 0; i < p->h.count; ++i) {
        struct vps_visit *const v = &p->rows[i];
        const struct vps_live *const r = &v->first;
        const struct vps_cutoff c = limit[v->window];
        if (v->kind >= VPS_RAPID) {
            v->flags |= vps_check_rapid(v, &p->rapid[rapid++], c, period);
        } else if (v->kind == VPS_ON_FIRST || v->kind == VPS_ON_LATE ||
                   (v->kind == VPS_STOPPED && v->boundary == 1 && r->age == vps_stop_ages[3])) {
            const struct vps_read *const s = v->kind == VPS_STOPPED ? &r->read[0] : &v->resume.read;
            const unsigned value = line(s->value);
            if ((vps_close_age(r, s) < c.old && value != PUB_START) ||
                (vps_open_age(r, s) > c.zero && value != 0))
                v->flags |= VPS_BAD_CUTOFF;
        }
        p->h.flags |= v->flags;
    }
}

static struct vps_visit vps_plan(const struct vps_run_header *h, unsigned cell, unsigned window, unsigned index)
{
    const unsigned step = cell % VPS_CELL_COUNT;
    const unsigned cut_count = sizeof vps_cuts / sizeof *vps_cuts;
    const unsigned near = step < VPS_IMMEDIATE ? 0 : step - VPS_IMMEDIATE;
    const unsigned kind = step >= VPS_ADJACENT_CELLS ? VPS_RAPID + (step - VPS_ADJACENT_CELLS) :
                          step < VPS_IMMEDIATE ? step : VPS_IMMEDIATE + near / (2 * cut_count);
    const unsigned boundary = kind >= VPS_RAPID ? 1 : 1 + (near / cut_count) % 2;
    const int cut = kind >= VPS_RAPID ? (h->horizontal == PUB_LINE ? VPS_RAPID_CUT : VPS_LONG_CUT) :
                    vps_cuts[near % cut_count];
    const unsigned period = vps_period(h);
    struct vps_visit v = {
        .kind = kind, .window = window, .boundary = boundary, .cut = cut,
        .first = {
            .origin = h->origin, .phase = index % 6, .age = vps_stop_ages[cell / VPS_CELL_COUNT],
            .ports = {VPS_REG(CURRENT), 0},
        },
    };
    if (kind == VPS_CURRENT_CONTROL)
        v.first.ports[1] = VPS_REG(CONTROL);
    if (kind == VPS_CONTROL_CURRENT) {
        v.first.ports[0] = VPS_REG(CONTROL);
        v.first.ports[1] = VPS_REG(CURRENT);
    }
    if (kind == VPS_SYNC)
        v.first.serial = 1;
    if (kind == VPS_DELAYED)
        v.first.read_at = v.first.age + 256;
    if (kind == VPS_STOPPED || kind == VPS_RUNNING)
        v.first.read_at = period * boundary + cut;
    if (kind == VPS_RUNNING)
        v.first.mode = 2;
    return v;
}

static unsigned vps_compact_check(const struct vps_run_header *h, unsigned window, int32_t old, int32_t zero,
                                  struct vps_compact_restart *rapid)
{
    const unsigned cell = VPS_ADJACENT_CELLS + 2 * window * VPS_CELL_COUNT;
    *rapid = (struct vps_compact_restart){.visit = vps_plan(h, cell, window, window)};
    struct vps_visit *const v = &rapid->visit;
    const unsigned period = vps_period(h);
    v->flags = vps_visit(v, period, &rapid->taps);
    if (old < (int)period - 96 || zero > (int)period + 96 || old > zero)
        v->flags |= VPS_BAD_REFERENCE;
    else if (!v->flags)
        v->flags = vps_check_rapid(v, &rapid->taps, (struct vps_cutoff){old, zero}, period);
    return v->flags;
}

static void vps_experiment(struct accu_result *result, unsigned profile)
{
    struct vps_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    struct vps_run_header *const h = &p->h;
    *h = (struct vps_run_header){.magic = VPS_MAGIC, .version = VPS_VERSION,
                                 .stride = sizeof(struct vps_visit), .elapsed = TICKS_READ()};
    if (!vps_install(h, profile)) {
        h->flags = BAD_CONFIG;
    } else {
        const bool reverse = !(profile & 1);
        const unsigned cells = VPS_SCOPE_ROWS / PUB_MODES;
        unsigned rapid = 0;
        for (unsigned mode = 0; mode < PUB_MODES && !(h->flags & RESTART_NO_START); ++mode) {
            const unsigned window = reverse ? PUB_MODES - 1 - mode : mode;
            vps_video(h, window);
            for (unsigned i = 0; i < cells; ++i) {
                struct vps_visit *const v = &p->rows[h->count];
                *v = vps_plan(h, reverse ? cells - 1 - i : i, window, h->count);
                ++h->count;
                struct vps_restart_reads *taps = v->kind >= VPS_RAPID ? &p->rapid[rapid++] : NULL;
                v->flags = vps_visit(v, vps_period(h), taps);
                h->flags |= v->flags;
                if (v->flags & RESTART_NO_START)
                    break;
            }
        }
        if (h->count == VPS_SCOPE_ROWS && !(h->flags & RESTART_NO_START))
            vps_score_restarts(p);
    }
    restore();
    snapshot(h->restored);
    if (!same_mode(h->saved, h->restored))
        h->flags |= BAD_RESTORE;
    h->elapsed = TICKS_READ() - h->elapsed;
    const size_t footer = h->count == VPS_SCOPE_ROWS ? sizeof p->rapid : 0;
    accu_probe_capture(VI_PUBLICATION_WITNESS, p, sizeof(*h) + h->count * sizeof(p->rows[0]) + footer);
    accu_exact(result, h->flags, 0);
}
