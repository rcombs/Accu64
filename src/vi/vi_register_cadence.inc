enum {
    VRC_EDGE = 1, VRC_TRAIN, VRC_EDGE_ID = 2421, VRC_TRAIN_ID = 2422,
    VRC_MAGIC = 0x56524331, /* VRC1 */
    VRC_ORIGIN = 0x560000, VRC_PIXELS = 320 * 240, VRC_VERTICAL = 0x002501ff, VRC_REFRESH_ENABLE = 0x20000,
    VRC_H_START = 108, VRC_PORTS = 2, VRC_SHAPES = 3, VRC_SHIFTS = 4, VRC_TAPS = 4,
    VRC_EDGE_CELLS = 3 * VRC_SHAPES * VRC_SHIFTS * VRC_TAPS,
    VRC_ROWS = PASSES * VRC_EDGE_CELLS, VRC_SHORT_EDGES = VRC_PORTS * VRC_SHAPES + 1,
};
enum { VRC_VI, VRC_MI };
enum { VRC_DEPENDENT, VRC_INDEPENDENT, VRC_ADJACENT };

static const uint32_t vrc_addresses[] = {0xa4400010u, 0xa4300008u};
static volatile const uint32_t *const vrc_refresh = (void *)0xa4700010u;
static const unsigned vrc_widths[] = {0, 32, 160, 320, 640};
static const unsigned vrc_ages[] = {POLL_AGE, 2880, 2900, 2920};
enum { VRC_WIDTHS = sizeof vrc_widths / sizeof *vrc_widths };

struct vrc_live {
    struct live base;
    uint32_t shift, old;
    struct read initial;
};
struct vrc_row {
    uint32_t visit, port, shape, shift, tap, age, compare, width, fields, flags;
    uint32_t before_mi, after_mi, after_cause, after_vi, ack;
    struct vrc_live sample;
};
struct vrc_packet {
    uint32_t magic, version, stride, id, profile, expected, complete, flags, elapsed;
    uint32_t code, pc, origin, vertical, control, saved_mask, restored_mask;
    struct vrc_row rows[VRC_ROWS];
};

#define VRC_LIVE (*(struct vrc_live *)ACCU_SCRATCH(cache_pressure_live))
#define VRC_PACKET (*(struct vrc_packet *)ACCU_SCRATCH(probe_packet))

_Static_assert(sizeof VRC_LIVE <= ACCU_cache_pressure_live_BYTES &&
               VRC_BYTES <= ACCU_cache_pressure_code_BYTES &&
               offsetof(struct vrc_live, shift) == VRC_SHIFT &&
               offsetof(struct vrc_live, old) == VRC_OLD &&
               offsetof(struct vrc_live, initial) == VRC_INITIAL &&
               sizeof(struct vrc_row) == 156 &&
               sizeof VRC_PACKET + 64 <= ACCU_probe_packet_BYTES, "VRC1 worker and packet layout");

extern const uint32_t accu_vi_register_cadence_image[], accu_vi_register_cadence_closes[][2];

static uint32_t vrc_horizontal(unsigned width)
{
    return (VRC_H_START << 16) | (VRC_H_START + width);
}

static bool vrc_train_video(unsigned width)
{
    /* Retire the previous field with an empty V window before changing H_END. */
    accu_vi_stop_scanout();
    vi[1] = VRC_ORIGIN;
    vi[2] = 320;
    vi[3] = 1023;
    vi[5] = 0x03e52239;
    vi[6] = NTSC_V;
    vi[7] = NTSC_H;
    vi[8] = (NTSC_H << 16) | NTSC_H;
    vi[11] = 0x000e0204;
    vi[12] = 512;
    vi[13] = 1024;

    const uint32_t horizontal = vrc_horizontal(width);
    return accu_vi_start_scanout(VI_CONTROL, horizontal, VRC_VERTICAL) &&
           vi[1] == VRC_ORIGIN && vi[9] == horizontal && vi[10] == VRC_VERTICAL;
}

static void vrc_restore(void)
{
    *mask = MI_CLEAR_MASK;
    ack_vi();
    accu_probe_restore_video();
    uint32_t command = 0;
    for (unsigned i = 0; i < 6; ++i)
        command |= (VRC_PACKET.saved_mask & (1u << i) ? 2u : 1u) << (2 * i);
    *mask = command;
    __asm__ volatile("sync" ::: "memory");
    VRC_PACKET.restored_mask = *mask;
}

static unsigned vrc_inspect(const struct vrc_row *r, bool train)
{
    const struct live *const s = &r->sample.base;
    unsigned flags = 0;
    if (!s->complete || !check_edge(&s->anchor) ||
        s->gate != s->anchor.last.lo + (s->anchor.first.hi - s->anchor.last.lo) / 2 + r->age ||
        s->anchor.last.value % 2 != s->anchor.first.value % 2)
        flags |= BAD_ANCHOR;
    if ((r->before_mi & MI_VI) || (r->after_mi ^ r->before_mi) != MI_VI ||
        !(r->after_cause & IP2) || (r->ack & MI_VI) ||
        (r->after_vi & 0x3fe) != r->compare)
        flags |= BAD_IRQ;

    if (!check_read(&s->sample.first) || (int32_t)(s->sample.first.lo - s->gate) < 0)
        flags |= BAD_SAMPLE;
    if (((s->anchor.first.value ^ r->after_vi) & 1) ||
        (r->port == VRC_VI && ((s->anchor.first.value ^ s->sample.first.value) & 1)))
        flags |= BAD_ANCHOR;
    if (r->tap) {
        if (s->polls != 1 || s->positive || (s->sample.first.value & s->mask) != r->sample.old)
            flags |= BAD_SAMPLE;
        return flags;
    }

    if (s->polls < 2 || !s->positive || !check_read(&s->sample.last) ||
        (s->sample.first.value & s->mask) != s->expected ||
        (s->sample.last.value & s->mask) != r->sample.old)
        flags |= BAD_SAMPLE;
    if (train) {
        const struct read *const initial = &r->sample.initial;
        if (s->polls >= VRC_MAX_POLLS || !check_read(initial) ||
            (initial->value & s->mask) != r->sample.old ||
            s->sample.first.lo - initial->lo > 3100)
            flags |= BAD_SAMPLE;
    } else if (s->sample.first.lo - s->gate > VCS_POLL_BUDGET) {
        flags |= BAD_SAMPLE;
    }

    if (r->port == VRC_VI && ((s->anchor.first.value ^ s->sample.last.value) & 1))
        flags |= BAD_ANCHOR;
    return flags;
}

static void vrc_score_train(struct accu_result *result, const struct vrc_row *r)
{
    const struct live *const s = &r->sample.base;
    const struct edge *const e = &s->sample;
    const int32_t measured = e->first.lo - r->sample.initial.lo;
    const unsigned intervals = s->polls - 1;
    const uint32_t cadence = e->first.lo - e->last.lo;
    if (r->port == VRC_MI) {
        /* The MI control runs at 51 quarter-Count ticks per iteration. */
        const int32_t residual = measured - (int32_t)((51 * intervals + 2) / 4);
        accu_timing_check(result, residual, -6, -3);
        accu_timing_check(result, cadence, 12, 13);
        accu_timing_check(result, e->last.hi - e->last.lo, 6, 7);
        accu_timing_check(result, e->first.hi - e->first.lo, 6, 7);
        return;
    }
    /* Initial-register preservation is shorter than a regular loop body.
       Score elapsed Count minus 18 times the actual number of intervals. */
    static const struct window residuals[VRC_WIDTHS][2] = {
        {{-6, -3}, {-6, -3}}, {{-6, 0}, {-6, -3}}, {{-3, 4}, {-5, 2}},
        {{2, 11}, {-1, 7}}, {{11, 22}, {10, 20}},
    };
    unsigned mode = 0;
    while (vrc_widths[mode] != r->width)
        ++mode;
    const struct window band = residuals[mode][r->age == 576];
    accu_timing_check(result, measured - (int32_t)(18 * intervals), band.lo, band.hi);

    accu_timing_check(result, cadence, 18, 18);
    accu_timing_check(result, e->last.hi - e->last.lo, 11, 12);
    accu_timing_check(result, e->first.hi - e->first.lo, 11, 14);
}

static void vrc_score(struct accu_result *result, bool train)
{
    for (unsigned i = 0; i < VRC_PACKET.complete; ++i) {
        const struct vrc_row *const r = &VRC_PACKET.rows[i];
        const struct live *const s = &r->sample.base;
        const struct edge *const e = &s->sample;
        if (train) {
            vrc_score_train(result, r);
            continue;
        }

        if (r->port == VRC_MI) {
            const unsigned lo = r->shape == VRC_DEPENDENT ? 7 : 6;
            accu_timing_check(result, e->first.hi - e->first.lo, lo, lo + 1);
            if (!r->tap)
                accu_timing_check(result, e->last.hi - e->last.lo, lo, lo + 1);
            continue;
        }
        const unsigned lo = r->shape == VRC_ADJACENT ? 11 : 12;
        const unsigned hi = lo + 1;

        if (r->tap) {
            accu_timing_check(result, e->first.hi - e->first.lo, lo, hi);
        } else {
            const unsigned last_lo = r->shape == VRC_DEPENDENT ? hi : lo;
            const unsigned first_hi = r->shape == VRC_DEPENDENT ? 15 : 14;
            accu_timing_check(result, e->last.hi - e->last.lo, last_lo, hi);
            accu_timing_check(result, e->first.hi - e->first.lo, last_lo, first_hi);
        }
    }
}

static void vrc_finish(struct accu_result *result)
{
    struct vrc_packet *const p = &VRC_PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    if (p->saved_mask != p->restored_mask)
        p->flags |= BAD_RESTORE;
    if (result->kind != ACCU_FAULT) {
        accu_exact(result, p->complete, p->expected);
        accu_exact(result, p->flags, 0);

        if (!p->flags && p->complete == p->expected)
            vrc_score(result, p->profile == VRC_TRAIN);
    }
    accu_probe_capture(p->id, p, offsetof(struct vrc_packet, rows) + p->complete * sizeof(struct vrc_row));
}

static bool vrc_visit(struct vrc_row *r, bool train, uint32_t previous)
{
    if (vi[3] != r->compare)
        vi[3] = r->compare;
    ack_vi();
    r->before_mi = *pending;
    VRC_LIVE = (struct vrc_live){
        .base = {
            .mask = r->port == VRC_VI ? 0x3fe : MI_VI,
            .expected = r->port == VRC_VI ? VCS_COMPARE : MI_VI,
            .single = train ? 2 : !!r->tap,
        },
        .shift = r->shift,
        .old = r->port == VRC_VI ? VCS_ANCHOR : 0,
    };
    void *const code = ACCU_SCRATCH(cache_pressure_code);
    void (*const worker)(struct vrc_live *, unsigned, uintptr_t) = code;
    worker(&VRC_LIVE, r->age, vrc_addresses[r->port]);
    r->sample = VRC_LIVE;

    if (VRC_LIVE.base.complete) {
        const uint32_t anchor = VRC_LIVE.base.anchor.first.hi;
        /* Past the compare, comfortably inside its line. Nobody samples
           MI STATUS or acknowledges VI in the measured aperture. */
        const uint32_t ready = anchor + (r->compare == VCS_COMPARE ? 3150 : 6150);
        while ((int32_t)(TICKS_READ() - ready) < 0) {}
        if (previous) {
            r->fields = (anchor - previous + FIELD_BASE / 2) / FIELD_BASE;
            if (r->fields != 1)
                r->flags |= BAD_ANCHOR;
        }
    }
    r->after_mi = *pending;
    r->after_cause = cause();
    r->after_vi = vi[4];
    ack_vi();
    r->ack = *pending;
    r->flags |= vrc_inspect(r, train);
    VRC_PACKET.flags |= r->flags;
    return VRC_LIVE.base.complete;
}

/* A dependent instruction exposes when the value returned by VI becomes usable.
 * Preserve the read order when comparing register transitions. */
static void vrc_transitions(bool small)
{
    struct vrc_packet *const p = &VRC_PACKET;
    const unsigned cells = small ? VRC_SHORT_EDGES : VRC_EDGE_CELLS;
    uint32_t previous = 0;
    for (unsigned visit = 0; visit < (small ? 1 : PASSES); ++visit)
        for (unsigned i = 0; i < cells; ++i) {
            unsigned cell = visit ? cells - 1 - i : i;
            const unsigned tap = small ? 0 : cell % VRC_TAPS;
            const unsigned phase = small ? 0 : cell / VRC_TAPS % VRC_SHIFTS;
            cell = small ? cell : cell / (VRC_TAPS * VRC_SHIFTS);
            const unsigned shape = cell % VRC_SHAPES;
            const unsigned pair = cell / VRC_SHAPES;
            volatile uint32_t *const pc = UncachedAddr((void *)(uintptr_t)p->pc);
            pc[1] = accu_vi_register_cadence_closes[shape][0];
            pc[2] = accu_vi_register_cadence_closes[shape][1];
            __asm__ volatile("sync" ::: "memory");
            inst_cache_hit_invalidate((void *)(uintptr_t)p->pc, 32);
            struct vrc_row *const row = &p->rows[p->complete++];
            *row = (struct vrc_row){
                .visit = visit, .port = pair == 1 ? VRC_MI : VRC_VI,
                .shape = shape, .shift = 2 * phase + visit, .tap = tap, .age = vrc_ages[tap],
                .compare = VCS_COMPARE + (pair == 2 ? 2 : 0),
            };
            if (!vrc_visit(row, false, previous))
                return;
            previous = row->sample.base.anchor.first.hi;
        }
}

static void vrc_trains(bool small)
{
    struct vrc_packet *const p = &VRC_PACKET;
    const unsigned count = small ? 2 : VRC_WIDTHS;
    const unsigned cells = small ? VRC_PORTS : 2 * VRC_PORTS * VRC_SHIFTS;
    if (!(*vrc_refresh & VRC_REFRESH_ENABLE)) {
        p->flags |= BAD_SETUP;
        return;
    }

    for (unsigned visit = 0; visit < (small ? 1 : PASSES); ++visit)
        for (unsigned i = 0; i < count; ++i) {
            const unsigned j = visit ? count - 1 - i : i;
            const unsigned width = vrc_widths[j * (small ? VRC_WIDTHS - 1 : 1)];
            if (!vrc_train_video(width)) {
                p->flags |= BAD_SETUP;
                return;
            }
            uint32_t previous = 0;
            for (unsigned k = 0; k < cells; ++k) {
                const unsigned cell = small ? 2 * VRC_SHIFTS * k : visit ? cells - 1 - k : k;
                struct vrc_row *const row = &p->rows[p->complete++];
                *row = (struct vrc_row){
                    .visit = visit, .width = width, .compare = VCS_COMPARE, .shape = VRC_ADJACENT,
                    .port = cell / (2 * VRC_SHIFTS), .shift = 2 * (cell % VRC_SHIFTS) + visit,
                    .age = cell & VRC_SHIFTS ? 576 : 64,
                };
                if (!vrc_visit(row, true, previous))
                    return;
                previous = row->sample.base.anchor.first.hi;
            }
        }

    if (!(*vrc_refresh & VRC_REFRESH_ENABLE))
        p->flags |= BAD_SETUP;
}

static void vrc_run(struct accu_result *result, unsigned id, bool train, bool small)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    uint32_t *surface = NULL;
    if (train) {
        surface = accu_expansion_workspace(VRC_ORIGIN - 4, VRC_PIXELS * 2 + 8);

        if (!surface) {
            accu_skip(result, ACCU_SKIP_EXPANSION);
            return;
        }
    }
    if (!quiet()) {
        accu_exact(result, BAD_SETUP, 0);
        return;
    }

    struct vrc_packet *const p = &VRC_PACKET;
    void *const code = ACCU_SCRATCH(cache_pressure_code);
    *p = (struct vrc_packet){
        .magic = VRC_MAGIC, .version = 1, .stride = sizeof(struct vrc_row), .id = id,
        .profile = train ? VRC_TRAIN : VRC_EDGE,
        .expected = train ? (small ? 2 * VRC_PORTS : PASSES * VRC_WIDTHS * 2 * VRC_PORTS * VRC_SHIFTS) :
                            (small ? VRC_SHORT_EDGES : VRC_ROWS),
        .elapsed = TICKS_READ(), .code = (uintptr_t)code, .pc = (uintptr_t)code + VCS_BODY,
        .control = VI_CONTROL, .origin = train ? VRC_ORIGIN : 0, .vertical = train ? VRC_VERTICAL : EMPTY,
        .saved_mask = *mask,
    };

    C0_WRITE_STATUS(C0_STATUS() & ~INTERRUPT_MASK);
    accu_probe_save_video();
    accu_on_cleanup(vrc_restore);
    accu_after_cleanup(vrc_finish);
    *mask = MI_CLEAR_MASK;
    *mask = 0x80;
    accu_install_code(code, accu_vi_register_cadence_image, VRC_BYTES);
    if (train) {
        const unsigned n = VRC_PIXELS / 2 + 1;
        surface[0] = surface[n] = 0x31aed864;

        memset(surface + 1, 0, VRC_PIXELS * 2);
        data_cache_hit_writeback_invalidate(surface, VRC_PIXELS * 2 + 8);
        vrc_trains(small);
        const volatile uint32_t *const backing = UncachedAddr(surface);
        if (backing[0] != 0x31aed864 || backing[n] != 0x31aed864 ||
            backing[1] || backing[n - 1])
            p->flags |= BAD_SETUP;
    } else if (video()) {
        vrc_transitions(small);
    } else {
        p->flags |= BAD_SETUP;
    }

    if (!quiet())
        p->flags |= BAD_SETUP;
}

static void vrc_edge_compact(struct accu_result *result) { vrc_run(result, VRC_EDGE_ID, false, true); }
static void vrc_train_compact(struct accu_result *result) { vrc_run(result, VRC_TRAIN_ID, true, true); }

static const struct accu_parameter_range vrc_profiles[] = {
    {VRC_EDGE, VRC_EDGE, 1, "VI and MI load use at line transition"},
    {VRC_TRAIN, VRC_TRAIN, 1, "Counted polling across horizontal fetch"},
};
static const struct accu_parameters vrc_parameters = {
    .ranges = vrc_profiles, .range_count = sizeof vrc_profiles / sizeof *vrc_profiles,
};
const struct accu_test_meta accu_meta_1584 = {.parameters = &vrc_parameters};
