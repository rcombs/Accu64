/* Sweep a quiet clear-HALT and three adjacent RSP command slots. The
   CPU and local RSP probes are on separate visits. A short BREAK-only
   program supplies an independent launch-relative Cause edge. */
enum {
    QSL_ID = 4141, QSL_MAGIC = 0x51534c31, /* QSL1 */
    QSL_LIMIT = 1600, QSL_PHASES = 3, QSL_SLOTS = 3, QSL_SLOT = 20, QSL_IP2 = 0x400,
    QSL_CPU_FIRST = 171, QSL_CPU_LAST = 226, QSL_IRQ_FIRST = 161, QSL_IRQ_LAST = 208,
    QSL_REVERSE_COMPACT = 7, QSL_REPLY = 256, QSL_BREAK_EDGE = 512,
};
enum { QSL_SHAM, QSL_SP, QSL_DP, QSL_BREAK };
enum { QSL_DRY, QSL_VI, QSL_CAUSE };
struct qsl_row {
    struct dlp_row base;
    uint16_t opening;
    uint8_t phase, shift, route, probe;
    uint16_t reserved;
};
struct qsl_packet {
    uint32_t magic, version, stride, profile, count, expected, flags, elapsed;
    uint32_t origin, reference, release_pc, load_pc, vi_tag, source, list;
    struct qsl_row rows[QSL_LIMIT];
};
struct qsl_patch {
    struct dlp_patch base;
    bool cause;
};
#define QSL_PACKET (*(struct qsl_packet *)ACCU_SCRATCH(probe_packet))
#define QSL_LEN(array) (sizeof(array) / sizeof(*(array)))
_Static_assert(sizeof(struct qsl_row) == 128 && sizeof QSL_PACKET <= ACCU_probe_packet_BYTES,
               "QSL1 packet and scratch placement");

/* Exact public edges, indexed by the measured release residue and IMEM
   slot shift. The two prepared-page command types share the VI window.
   BREAK has its own cut and never issues a command. */
static const struct qsl_edges {
    uint8_t vi_first, cause_first;
} qsl_edges[QSL_PHASES][QSL_SLOTS] = {
    {{189, 202}, {190, 204}, {192, 205}},
    {{188, 201}, {189, 203}, {191, 204}},
    {{188, 202}, {190, 203}, {191, 205}},
};
static const int8_t qsl_vi_offsets[] = {-1, 0, 4, 5, 8, 9};

static unsigned qsl_local_edge(unsigned shift, unsigned tap)
{
    return QSL_SLOT + shift + (tap == HEAD ? 17 : 16);
}

static unsigned qsl_window(unsigned opening, unsigned first, unsigned phase)
{
    /* Windows starting on residue one of the guarded CPU/RCP cycle
       have one distinct peak, independent of which local route ran. */
    static const uint8_t single_peak[] = {3, 3, 3, 3, 3, 5, 3, 3, 2};
    const unsigned offset = opening - first;
    if ((first + phase) % 3 == 1)
        return offset < QSL_LEN(single_peak) ? single_peak[offset] : 0;
    return dvc_window(opening, first);
}

static unsigned qsl_grade_row(const struct qsl_packet *p, const struct qsl_row *r)
{
    static const uint8_t idle[] = {27, 28, 27};
    const struct rcs_clock *const c = &r->base.clock;
    const unsigned half = c->release[1] - c->release[0] - 1;
    const unsigned phase = accu_count_phase_elapsed(c->release[2], p->origin, half);
    const unsigned opening = dvc_opening(c);
    uint32_t cycles;
    if (phase != r->phase || opening != r->opening || c->released - c->release[2] != 2 ||
        !accu_count_phase_cycles(c->access, &cycles))
        return CLOCK;

    const struct qsl_edges *const e = &qsl_edges[phase][r->shift];
    unsigned flags = 0;
    if (r->probe == QSL_VI) {
        const unsigned delay = r->route != QSL_SHAM ? qsl_window(opening, e->vi_first, phase) : 0;
        if (cycles != idle[(opening + phase) % 3] + delay)
            flags |= QSL_REPLY;
        if (c->value != p->vi_tag)
            flags |= PAYLOAD;
    } else if (r->probe == QSL_CAUSE) {
        if (cycles != 6 || !!(c->value & QSL_IP2) != (opening >= e->cause_first))
            flags |= QSL_BREAK_EDGE;
    } else if (cycles != 5 || c->value) {
        flags |= CLOCK;
    }

    const struct dlp_key *const k = &r->base.key;
    if (k->tap == HEAD) {
        const bool visible = r->route == QSL_SP && k->slot >= qsl_local_edge(r->shift, HEAD);
        if (r->base.observed != (visible ? word(0) : ~word(0)))
            flags |= PROGRESS;
    } else if (k->tap == CURRENT) {
        const bool visible = r->route == QSL_DP && k->slot >= qsl_local_edge(r->shift, CURRENT);
        if (r->base.observed != DP_SAME + 8 * visible)
            flags |= PROGRESS;
    }
    return flags;
}

static void qsl_grade(struct qsl_packet *p)
{
    struct qsl_match { uint32_t ri, lo, hi; } match[QSL_PHASES][QSL_SLOTS] = {0};
    for (unsigned i = 0; i < p->count; ++i) {
        struct qsl_row *const r = &p->rows[i];
        const struct rcs_clock *const c = &r->base.clock;
        struct qsl_match *const m = &match[r->phase][r->shift];
        const uint32_t lo = c->release[2] - c->edge[1], hi = c->release[2] - c->edge[0];
        if (!m->hi)
            *m = (struct qsl_match){c->ri[1], lo, hi};
        if (lo > m->lo)
            m->lo = lo;
        if (hi < m->hi)
            m->hi = hi;
        if (m->ri != c->ri[1] || m->lo > m->hi)
            r->base.flags |= ANCHOR;
        r->base.flags |= qsl_grade_row(p, r);
        p->flags |= r->base.flags;
    }
}

extern const uint32_t rcs_cpu_terminal[], rcs_cpu_settle[], rcs_rsp_prepared[];

static bool qsl_install(bool cause)
{
    uint32_t image[ACCU_rcs_cpu_BYTES / 4];
    const size_t words = dvc_image(image, QSL_LEN(image));
    if (!words)
        return false;

    /* The BREAK arm replaces LW in its original branch delay slot.
       Every arm skips the terminal poll and uses the same quiet dwell
       before it saves anything or samples terminal device state. */
    if (cause)
        image[rcs_cpu_load - rcs_cpu] = 0x40036800u; /* MFC0 v1, Cause. */
    const unsigned terminal = rcs_cpu_terminal - rcs_cpu;
    image[terminal] = 0x34050002u; /* ORI a1, zero, 2, saved as a1 - 2. */
    image[terminal + 1] = 0x10000000u | ((rcs_cpu_settle - rcs_cpu - terminal - 2) & 0xffffu);
    image[terminal + 2] = 0x00003825u; /* OR a3, zero, zero. */
    accu_install_code((void *)RCS_CPU, image, words * 4);
    return true;
}

static bool qsl_stage(struct qsl_patch *patch, struct qsl_row *r)
{
    const bool cause = r->route == QSL_BREAK;
    if (cause != patch->cause) {
        if (!qsl_install(cause))
            return false;
        for (unsigned i = 0; i < (unsigned)(rcs_rsp_prepared - rcs_rsp); ++i)
            imem[i] = cause ? 0 : rcs_rsp[i];
        patch->cause = cause;
    }

    if (!dlp_stage(&r->base.key, &patch->base))
        return false;
    /* The empty CPU END in setup fixes the idle cursor. The only
       nonempty END, when selected, comes from the same slot as RD_LEN. */
    imem[RCS_OFFER] = 0;
    const unsigned slot = RCS_OFFER + r->base.key.sp_slot;
    if (r->route == QSL_DP)
        imem[slot] = *rcs_dp_end;
    if (cause)
        imem[slot] = *rcs_rsp_break;
    dma_barrier();
    return !(C0_CAUSE() & QSL_IP2);
}

static bool qsl_visit(struct qsl_packet *p, struct qsl_patch *patch, unsigned phase, unsigned shift,
                      unsigned route, unsigned opening, unsigned probe, unsigned tap, unsigned tap_slot)
{
    if (p->count >= QSL_LIMIT) {
        p->flags |= SETUP;
        return false;
    }
    struct qsl_row *const r = &p->rows[p->count++];
    *r = (struct qsl_row){.base.key = {.words = route == QSL_DP, .sp = route == QSL_SP,
                                     .sp_slot = QSL_SLOT + shift, .tap = tap, .slot = tap_slot},
                          .opening = opening, .phase = phase, .shift = shift, .route = route, .probe = probe};
    const unsigned stop = route == QSL_BREAK ? RCS_OFFER + QSL_SLOT + shift : rcs_rsp_break - rcs_rsp;
    const uintptr_t port = probe == QSL_DRY ? 0 : dvc_ports[DVC_VI];
    if (!qsl_stage(patch, r)) {
        r->base.flags = SETUP;
    } else if (dlp_run(&r->base, p->origin, phase, DVC_LAST_OPEN - opening, port)) {
        r->base.flags = dlp_inspect(p->origin, &r->base, 176, phase, stop, false);
        if (!(C0_CAUSE() & QSL_IP2))
            r->base.flags |= RETIRE;
        *sp_status = SP_WSTATUS_CLEAR_INTR;
        dma_barrier();
        if ((*mi_interrupt & 1) || vi[3] != p->vi_tag)
            r->base.flags |= RETIRE;
    }
    p->flags |= r->base.flags;
    return !(r->base.flags & (SETUP | RETIRE));
}

static void qsl_sweep(struct qsl_packet *p, struct qsl_patch *patch, unsigned phase, bool compact, bool reverse)
{
    enum { CPU_VISITS = (QSL_CPU_LAST - QSL_CPU_FIRST + 1) * 6,
           IRQ_VISITS = QSL_IRQ_LAST - QSL_IRQ_FIRST + 1,
           LOCAL_FIRST = 11, LOCAL_VISITS = 14 * 4,
           COMPACT_CPU = QSL_LEN(qsl_vi_offsets) * 6, COMPACT_IRQ = 2, COMPACT_LOCAL = 2 * 4 };
    _Static_assert((CPU_VISITS + IRQ_VISITS + LOCAL_VISITS) * QSL_SLOTS <= QSL_LIMIT &&
                   (COMPACT_CPU + COMPACT_IRQ + COMPACT_LOCAL) * QSL_PHASES * QSL_SLOTS <= QSL_LIMIT,
                   "QSL1 compact and expanded sweeps fit the packet");
    const unsigned cpu = compact ? COMPACT_CPU : CPU_VISITS;
    const unsigned irq = compact ? COMPACT_IRQ : IRQ_VISITS;
    const unsigned per_slot = cpu + irq + (compact ? COMPACT_LOCAL : LOCAL_VISITS);
    const unsigned count = per_slot * QSL_SLOTS;
    p->expected += count;
    for (unsigned i = 0; i < count; ++i) {
        const unsigned index = reverse ? count - 1 - i : i;
        const unsigned slot = index / per_slot, visit = index % per_slot;
        const struct qsl_edges *const e = &qsl_edges[phase][slot];
        if (visit < cpu) {
            const unsigned step = visit / 6;
            const unsigned opening = compact ? e->vi_first + qsl_vi_offsets[step] : QSL_CPU_FIRST + step;
            const unsigned route = visit % 6 / 2;
            if (!qsl_visit(p, patch, phase, slot, route, opening, visit % 2, UNTOUCHED, 0))
                return;
        } else if (visit < cpu + irq) {
            const unsigned opening = (compact ? e->cause_first - 1 : QSL_IRQ_FIRST) + visit - cpu;
            if (!qsl_visit(p, patch, phase, slot, QSL_BREAK, opening, QSL_CAUSE, UNTOUCHED, 0))
                return;
        } else {
            const unsigned local = visit - cpu - irq;
            const unsigned tap = local % 4 < 2 ? HEAD : CURRENT;
            const unsigned route = local % 2 ? (tap == HEAD ? QSL_SP : QSL_DP) : QSL_SHAM;
            const unsigned first = compact ? qsl_local_edge(slot, tap) - 1 : QSL_SLOT + slot + LOCAL_FIRST;
            const unsigned observe = first + local / 4;
            if (!qsl_visit(p, patch, phase, slot, route, 171, QSL_DRY, tap, observe))
                return;
        }
    }
}

static void qsl_capture(struct accu_result *result)
{
    (void)result;
    struct qsl_packet *const p = &QSL_PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    accu_probe_capture(QSL_ID, p, offsetof(struct qsl_packet, rows) + p->count * sizeof(*p->rows));
}

static void qsl_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    struct qsl_packet *const p = &QSL_PACKET;
    memset(p, 0, offsetof(struct qsl_packet, rows));
    p->magic = QSL_MAGIC;
    p->version = 1;
    p->stride = sizeof(*p->rows);
    p->profile = accu_test_argument();
    p->elapsed = TICKS_READ();
    p->release_pc = RCS_CPU + 4 * (rcs_cpu_release - rcs_cpu);
    p->load_pc = RCS_CPU + 4 * (rcs_cpu_load - rcs_cpu);
    p->source = SP_ADDRESS;
    p->list = DP_SAME;
    accu_after_cleanup(qsl_capture);
    if (p->profile > QSL_REVERSE_COMPACT || !accu_probe_quiet_ntsc_video() || accu_refresh_devices_busy()) {
        p->flags = SETUP;
        goto done;
    }

    *mask = 0x5556u;
    p->reference = accu_rdp_entry_phase(&p->origin);
    vi[3] = DVC_VI_TAG;
    p->vi_tag = vi[3];
    if (!p->reference || p->vi_tag != DVC_VI_TAG || !dlp_seed() || !qsl_install(false)) {
        p->flags = SETUP | ANCHOR;
        goto done;
    }
    for (unsigned i = 0; i < (unsigned)(rcs_rsp_end - rcs_rsp); ++i)
        imem[i] = rcs_rsp[i];
    dma_barrier();

    struct qsl_patch patch = {0};
    if (!p->profile || p->profile == QSL_REVERSE_COMPACT) {
        const bool reverse = p->profile == QSL_REVERSE_COMPACT;
        for (unsigned i = 0; i < QSL_PHASES && !p->flags; ++i)
            qsl_sweep(p, &patch, reverse ? QSL_PHASES - 1 - i : i, true, reverse);
    } else {
        qsl_sweep(p, &patch, (p->profile - 1) / 2, false, !(p->profile & 1));
    }
    if (!p->flags)
        qsl_grade(p);

done:
    if (p->count != p->expected || !p->count)
        p->flags |= SETUP;
    if (result->kind != ACCU_FAULT)
        accu_exact(result, p->flags, 0);
}

static const struct accu_parameter_range qsl_ranges[] = {
    {1, 6, 1, "Forward and reverse quiet-launch sweeps at three release phases"},
    {QSL_REVERSE_COMPACT, QSL_REVERSE_COMPACT, 1, "Compact visits in reverse order"},
};
static const struct accu_parameters qsl_parameters = {
    .ranges = qsl_ranges, .range_count = QSL_LEN(qsl_ranges),
};
const struct accu_test_meta accu_meta_4141 = {.parameters = &qsl_parameters};
