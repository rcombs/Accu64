#include "si_idle_descriptor_layout.h"

#define JID_TEXT __attribute__((noipa, section(".text.accu64.after_scopes.final.360.si_idle_descriptor")))
#define JID_DATA __attribute__((section(".rodata.accu64.after_scopes.final.360.si_idle_descriptor")))

enum {
    JID_ID = 4199, JID_MAGIC = 0x4a494431, /* JID1 */
    JID_SETUP = 1, JID_STATE = 2, JID_DATA_ERROR = 4, JID_PHASE = 8,
    JID_RESTORE = 16, JID_TIMING = 32,
    JID_STALE = 0, JID_REPARSED, JID_HISTORIES,
    JID_TERMINATOR = 0, JID_SKIPS, JID_PADDED_SKIPS, JID_IMAGES,
    JID_GUARD_WORD = 14,
    JID_EARLY_SLOT = 150, JID_PHASE_CUT = 54, JID_GUARD_SKEW = 3,
    JID_BLOCKED_WORDS = 2, JID_FIRST_RECOVERY = RDS_RECOVERY_WORDS - RDS_RETIREMENT_WORDS,
    JID_RECOVERY_SKEW = 4,
    JID_IRQ_SKEW = 32, JID_IDLE_SKEW = PRF_PERIOD,
};

static const uint8_t jid_default_phases[] JID_DATA = {0, 25, 52, 73};

struct jid_trace {
    uint32_t opening[3], reference[3], offer[3], poll[3], load_open[3], load_close[3];
    uint32_t guard, value, first_poll, dram;
    struct puc_edges rd;
    struct puc_ack ack;
    uint32_t inherited_error, reserved;
};
struct jid_row {
    uint32_t image, history, phase, reverse, flags, fault;
    uint32_t parse_control, transport_control, status, mi;
    uint32_t packet[WORDS];
    struct jid_trace trace;
};
struct jid_report {
    uint32_t magic, version, stride, expected, complete, flags, profile, elapsed;
    uint32_t code, offer_pc, poll_pc, load_pc, origin, destination, ri_before, ri_after;
    struct jid_row rows[];
};

_Static_assert(sizeof(struct jid_trace) == JID_TRACE_BYTES &&
               sizeof(struct jid_trace) <= ACCU_si_upload_trace_BYTES &&
               offsetof(struct jid_trace, reference) == JID_REFERENCE &&
               offsetof(struct jid_trace, load_close) == JID_LOAD_CLOSE &&
               offsetof(struct jid_trace, rd) == JID_EDGES &&
               offsetof(struct jid_trace, ack) == JID_ACK &&
               sizeof(struct jid_report) + JID_IMAGES * JID_HISTORIES * PRF_PERIOD *
               sizeof(struct jid_row) <= ACCU_probe_packet_BYTES, "JID1 live and capture layout");

extern const uint32_t jid_image[], jid_end[], jid_offer[], jid_poll[], jid_load[];
typedef unsigned jid_runner(struct jid_trace *, uint32_t, uint32_t, unsigned);

static JID_TEXT uint32_t jid_word(unsigned image, unsigned word, unsigned command)
{
    uint32_t value = 0;
    for (unsigned lane = 0; lane < 4; ++lane) {
        const unsigned pos = 4 * word + lane;
        unsigned byte = 0xff;
        /* FE closes an empty list. Otherwise use exactly five zero
           channel skips, with FF at every other parser position. */
        if (pos == 63)
            byte = command;
        else if (image == JID_TERMINATOR && pos == 0)
            byte = 0xfe;
        else if ((image == JID_SKIPS && pos < 5) ||
                 (image == JID_PADDED_SKIPS && pos < 10 && (pos & 1)))
            byte = 0;
        value = (value << 8) | byte;
    }
    return value;
}

static bool jid_clear_control(uint32_t control, unsigned image)
{
    return control == jid_word(image, WORDS - 1, 0);
}

static JID_TEXT bool jid_upload(volatile uint32_t *source, unsigned image, unsigned command,
                                uint32_t inherited_error, uint32_t *control)
{
    if (!puc_pending(si[SI_STATUS], *mi_irq, inherited_error, false))
        return false;
    for (unsigned i = 0; i < WORDS; ++i)
        source[i] = jid_word(image, i, command);
    fence();
    if (!write_packet(source))
        return false;
    /* The WR64B interrupt can precede parser completion. Give both
       histories the same dwell before touching the next transfer. */
    const uint32_t ack = count_now();
    while (count_now() - ack < PRD_SETTLED)
        ;
    *control = pif_ram[WORDS - 1];
    return jid_clear_control(*control, image) && puc_pending(si[SI_STATUS], *mi_irq, inherited_error, false);
}

static JID_TEXT unsigned jid_check(const struct jid_report *p, struct jid_row *r,
                                   volatile const struct si_scratch *work)
{
    const struct jid_trace *const t = &r->trace;
    const uint32_t inherited_error = t->inherited_error;
    unsigned flags = 0;
    if (!puc_edge_within(&t->rd, t->offer[0], inherited_error, JID_LIMIT) ||
        !puc_pending(t->ack.status, t->ack.mi, inherited_error, false) ||
        !puc_pending(r->status, r->mi, inherited_error, false) ||
        t->ack.lo - t->load_close[2] > 256 || t->ack.hi - t->ack.lo > 256)
        flags |= JID_STATE;

    const unsigned opening = 2 * ((t->opening[0] - p->origin) % 3) + puc_half(t->opening);
    const uint32_t idle = t->rd.idle_hi - t->reference[0], irq = t->rd.irq_hi - t->reference[0];
    const unsigned terminal = idle > irq ? idle : irq;
    const unsigned recovery = (terminal + SIR_PERIOD_COUNT - 1) / SIR_PERIOD_COUNT + JID_RECOVERY_LEAD;
    if (opening != RDS_GUARD_PHASE || !puc_taps(t->opening) || !puc_taps(t->reference) ||
        !puc_taps(t->offer) || !puc_taps(t->poll) || !puc_taps(t->load_open) ||
        !puc_taps(t->load_close) || puc_clocks(t->reference, t->offer) != JID_GATE_CLOCKS + (int)r->phase ||
        puc_clocks(t->reference, t->poll) != JID_POLL_CLOCKS ||
        t->first_poll - t->poll[0] != (puc_half(t->poll) + PRF_POLL_SKEW) / 2 ||
        puc_clocks(t->reference, t->load_open) != (int)(recovery * PRF_PERIOD) ||
        t->load_close[0] - t->load_open[0] > JID_LIMIT)
        flags |= JID_PHASE;

    const uint32_t guard = jid_word(r->image, JID_GUARD_WORD, 0);
    if (!jid_clear_control(r->parse_control, r->history == JID_STALE ? JID_TERMINATOR : r->image) ||
        !jid_clear_control(r->transport_control, r->image) ||
        t->guard != guard || t->value != guard || t->dram != p->destination + 56)
        flags |= JID_DATA_ERROR;
    for (unsigned i = 0; i < WORDS; ++i) {
        r->packet[i] = work->right[i];
        const uint32_t want = jid_word(r->image, i, 0);
        if (r->packet[i] != want || pif_ram[i] != want || work->left[i] != want)
            flags |= JID_DATA_ERROR;
    }
    for (unsigned i = WORDS; i < ZONE_WORDS; ++i)
        if (work->right[i] != guard_word(1, i) || work->left[i] != guard_word(0, i))
            flags |= JID_DATA_ERROR;
    return flags;
}

static JID_TEXT bool jid_timing(const struct jid_row *r)
{
    const struct jid_trace *const t = &r->trace;
    const unsigned half = puc_half(t->reference);
    const int idle_lo = 2 * (int)(t->rd.idle_lo - t->reference[0]) - (int)half;
    const int idle_hi = 2 * (int)(t->rd.idle_hi - t->reference[0]) - (int)half + 1;
    const int irq_lo = 2 * (int)(t->rd.irq_lo - t->reference[0]) - (int)half;
    const int irq_hi = 2 * (int)(t->rd.irq_hi - t->reference[0]) - (int)half + 1;
    const int close = puc_clocks(t->reference, t->load_close);

    /* The guard's possible bridge slip straddles the cut. Background
       words can defer an idle offer or the following LW by up to two
       serial periods. The BUSY aperture extends into the serial word
       after the candidate slot. Both latches and recovery must still
       admit that same completion slot. */
    const int first = JID_EARLY_SLOT + (r->phase >= JID_PHASE_CUT + JID_GUARD_SKEW);
    const int last = JID_EARLY_SLOT + (r->phase >= JID_PHASE_CUT - JID_GUARD_SKEW) + JID_BLOCKED_WORDS;
    const int recovery_slot = (close + PRF_PERIOD / 2) / PRF_PERIOD;
    const int error = close - recovery_slot * PRF_PERIOD;
    /* Keep the absolute floor even when publication lands a word
       later and the fixed-phase LW still returns at the same clock. */
    if (error < -JID_RECOVERY_SKEW || error > JID_RECOVERY_SKEW ||
        recovery_slot < first + JID_FIRST_RECOVERY + 1)
        return false;
    for (int slot = first; slot <= last; ++slot) {
        const int clock = slot * PRF_PERIOD;
        const int recovery = recovery_slot - slot;
        if (idle_hi >= clock - JID_GUARD_SKEW && idle_lo <= clock + JID_IDLE_SKEW &&
            irq_hi >= clock - JID_GUARD_SKEW && irq_lo <= clock + JID_IRQ_SKEW &&
            recovery >= JID_FIRST_RECOVERY && recovery <= JID_FIRST_RECOVERY + 1 + JID_BLOCKED_WORDS)
            return true;
    }
    return false;
}

static JID_TEXT void si_idle_descriptors(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }

    volatile struct si_scratch *const work = uncached_scratch();
    accu_probe_save_video();
    if (!claim_si_at(result, work, release_si_and_restore_video))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    /* Earlier busy-write tests can leave SI DMA error set until reset. */
    const uint32_t inherited_error = si[SI_STATUS] & SI_ERROR;
    const unsigned profile = accu_test_argument();
    const unsigned phases = profile ? PRF_PERIOD : sizeof jid_default_phases;
    const unsigned cohort = phases * JID_IMAGES * JID_HISTORIES;
    const unsigned bytes = 4 * (jid_end - jid_image);
    struct jid_report *const p = (void *)ACCU_SCRATCH(probe_packet);
    struct jid_trace *const live = (void *)ACCU_SCRATCH(si_upload_trace);
    volatile const uint32_t *const ri = (void *)0xa4700010u;
    const uint32_t start = count_now();
    *p = (struct jid_report){
        .magic = JID_MAGIC, .version = 1, .stride = sizeof(struct jid_row),
        .expected = profile ? cohort : 2 * cohort, .profile = profile, .code = JID_CODE,
        .offer_pc = JID_CODE + 4 * (jid_offer - jid_image),
        .poll_pc = JID_CODE + 4 * (jid_poll - jid_image),
        .load_pc = JID_CODE + 4 * (jid_load - jid_image),
        .destination = physical(work->right), .ri_before = *ri,
    };
    if (bytes > JID_CODE_BYTES || !accu_guard_rcp_origin(&p->origin) ||
        !accu_probe_quiet_ntsc_video() || !(p->ri_before & SIR_RI_ENABLE)) {
        p->flags = JID_SETUP;
        goto finish;
    }
    accu_install_code((void *)JID_CODE, jid_image, bytes);

    for (unsigned i = 0; i < p->expected; ++i) {
        const bool reverse = profile == 2 || i >= cohort;
        const unsigned cell = reverse ? p->expected - 1 - i : i;
        const unsigned phase = cell / (JID_IMAGES * JID_HISTORIES);
        struct jid_row *const r = &p->rows[p->complete++];
        *r = (struct jid_row){
            .image = (cell / JID_HISTORIES) % JID_IMAGES, .history = cell % JID_HISTORIES,
            .phase = profile ? phase : jid_default_phases[phase], .reverse = reverse,
            .trace.inherited_error = inherited_error,
        };
        const unsigned parsed = r->history == JID_STALE ? JID_TERMINATOR : r->image;

        for (unsigned j = 0; j < ZONE_WORDS; ++j) {
            work->left[j] = guard_word(0, j);
            work->right[j] = guard_word(1, j);
        }
        changed_packet = true;
        /* Exactly one parse followed by one transport on both arms.
           The transport leaves the same 64 bytes for the timed read. */
        if (!jid_upload(work->left, parsed, 1, inherited_error, &r->parse_control) ||
            !jid_upload(work->left, r->image, 0, inherited_error, &r->transport_control)) {
            r->status = si[SI_STATUS];
            r->mi = *mi_irq;
            p->flags |= r->flags = JID_SETUP;
            break;
        }

        memset(live, 0, sizeof *live);
        while (count_now() > UINT32_MAX - 2 * JID_LIMIT)
            ;
        r->fault = ((jid_runner *)JID_CODE)(live, p->destination, p->origin, r->phase);
        r->trace = *live;
        r->trace.inherited_error = inherited_error;
        r->status = si[SI_STATUS];
        r->mi = *mi_irq;
        r->flags = r->fault ? JID_SETUP : jid_check(p, r, work);
        if (!r->flags && !jid_timing(r))
            r->flags |= JID_TIMING;
        p->flags |= r->flags;
        if (r->flags & (JID_SETUP | JID_STATE))
            break;
    }
finish:
    p->ri_after = *ri;
    if (p->complete != p->expected || (p->ri_before ^ p->ri_after) & ~SIR_RI_BANK)
        p->flags |= JID_SETUP;
    if (changed_packet) {
        if (rds_restore_packet(work))
            changed_packet = false;
        if (changed_packet || !puc_pending(si[SI_STATUS], *mi_irq, inherited_error, false))
            p->flags |= JID_RESTORE;
    }
    p->elapsed = count_now() - start;
    accu_probe_capture(JID_ID, p, sizeof *p + p->complete * p->stride);
    accu_exact(result, p->flags, 0);
}

static const struct accu_parameter_range jid_ranges[] = {{1, 2, 1, "All 96 serial phases, forward or reverse"}};
static const struct accu_parameters jid_params = {.ranges = jid_ranges, .range_count = 1};
const struct accu_test_meta accu_meta_4199 = {.parameters = &jid_params};

ACCU_TEST_TABLE(accu_joybus_idle_descriptor_tests) = {
    {JID_ID, "si.joybus.idle-descriptors", si_idle_descriptors,
     .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4199},
    {0},
};

#undef JID_TEXT
#undef JID_DATA
