#include "si_upload_read_layout.h"

#define PUR_TEXT __attribute__((noipa, section(".text.accu64.after_scopes.final.3.si_upload_read")))
#define PUR_DATA __attribute__((section(".rodata.accu64.after_scopes.final.3.si_upload_read")))

enum { PUR_MAGIC = 0x50555231, PUR_PERIOD = 2 * SIR_PERIOD, PUR_CLOSE_SKEW = 3,
       PUR_READ_FLOOR = 2 * SIR_MIN_READ_COUNT - 1, PUR_WRITE_RECOVERY = 33 * PUR_PERIOD / 2 };
static const uint16_t pur_dwell[] PUR_DATA = {0, 14, 15, 16, 17, 18, 19, 192};
static const uint8_t pur_phase[] PUR_DATA = {0, 1, 2, 3, 4, 5, 48, 49};
enum { PUR_PHASES = sizeof pur_phase / sizeof *pur_phase, PUR_AGES = sizeof pur_dwell / sizeof *pur_dwell,
       PUR_MODES = PUR_REST + 1, PUR_ARMS = PUR_AGES * PUR_PHASES * PUR_MODES, PUR_ROWS = 2 * PUR_ARMS };

struct pur_trace {
    uint32_t reference[3], reference_value, pre_status, pre_mi;
    uint32_t write_open[3], write_close[3];
    struct puc_edges edge;
    struct puc_ack ack;
    uint32_t read_open[3], read_close[3], value, post_status, post_mi;
    uint32_t gate, gate_half, reserved;
};
struct pur_row {
    uint32_t mode, dwell, phase, reverse, flags;
    struct pur_trace trace;
};
struct pur_packet {
    uint32_t magic, version, stride, expected, complete, flags, elapsed;
    uint32_t code, read_pc, address, origin, ri_before, ri_after, initial_status, initial_mi;
    struct pur_row row[PUR_ROWS];
};
_Static_assert(sizeof(struct pur_trace) == PUR_TRACE_BYTES &&
               sizeof(struct pur_trace) <= ACCU_si_upload_trace_BYTES &&
               offsetof(struct pur_trace, reference_value) == PUR_REFERENCE_VALUE &&
               offsetof(struct pur_trace, pre_mi) == PUR_PRE_MI &&
               offsetof(struct pur_trace, write_open) == PUR_WRITE_OPEN &&
               offsetof(struct pur_trace, write_close) == PUR_WRITE_CLOSE &&
               offsetof(struct pur_trace, edge) == PUR_EDGES &&
               offsetof(struct pur_trace, ack) == PUR_ACK &&
               offsetof(struct pur_trace, read_open) == PUR_READ_OPEN &&
               offsetof(struct pur_trace, read_close) == PUR_READ_CLOSE &&
               offsetof(struct pur_trace, value) == PUR_READ_VALUE &&
               offsetof(struct pur_trace, gate) == PUR_GATE &&
               offsetof(struct pur_trace, gate_half) == PUR_GATE_HALF &&
               offsetof(struct pur_packet, row) == 60 && sizeof(struct pur_row) == 164 &&
               sizeof(struct pur_packet) <= ACCU_probe_packet_BYTES, "PUR1 sampler and packet layout");
extern const uint32_t pur_image[], pur_end[], pur_read[];
typedef unsigned pur_runner(volatile struct pur_trace *, unsigned, unsigned, unsigned);

static uint32_t pur_packet_word(unsigned word, bool replacement)
{
    if (!word)
        return 0xfe000000u;
    if (word == WORDS - 1)
        return 0;
    return word == 1 && replacement ? SI_POSTED_TAG : packet_word(word);
}

static PUR_TEXT unsigned pur_check(const struct pur_row *r, unsigned inherited_error)
{
    const struct pur_trace *const t = &r->trace;
    unsigned flags = 0;
    if (!puc_pending(t->pre_status, t->pre_mi, inherited_error, false) ||
        !puc_pending(t->post_status, t->post_mi, inherited_error, false))
        flags |= OWNER_DIRECT;
    if (!puc_taps(t->reference) || !puc_taps(t->read_open) || !puc_taps(t->read_close) ||
        t->read_open[2] != t->gate || puc_half(t->read_open) != t->gate_half ||
        (puc_clocks(t->reference, t->read_open) + 6) % PUR_PERIOD != (int)r->phase ||
        t->read_close[0] - t->read_open[2] > 4096)
        flags |= OWNER_SETUP;
    if (t->reference_value != pur_packet_word(2, false) || t->value != SI_POSTED_TAG)
        flags |= OWNER_WORDS;
    if (r->mode == PUR_REST)
        return flags;

    const struct puc_edges *const e = &t->edge;
    const uint32_t ready_lo = (int32_t)(e->idle_lo - e->irq_lo) < 0 ? e->irq_lo : e->idle_lo;
    const uint32_t ready_hi = (int32_t)(e->idle_hi - e->irq_hi) < 0 ? e->irq_hi : e->idle_hi;
    if (!puc_edge_seen(e, t->write_open[0], inherited_error) ||
        !puc_pending(t->ack.status, t->ack.mi, inherited_error, false) ||
        t->ack.lo - ready_hi > 256 || t->ack.hi - t->ack.lo > 256)
        flags |= OWNER_DIRECT;
    if (!puc_taps(t->write_open) || !puc_taps(t->write_close) ||
        puc_clocks(t->reference, t->write_open) + 6 != 2 * PWC_UPLOAD_AT ||
        t->read_open[2] - t->ack.hi > r->dwell + 256 ||
        t->read_open[2] - ready_hi < r->dwell ||
        t->read_open[2] - ready_lo > r->dwell + 256)
        flags |= OWNER_SETUP;
    return flags;
}

static PUR_TEXT void pur_score(struct accu_result *result, const struct pur_packet *p)
{
    for (unsigned i = 0; i < p->complete; ++i) {
        const struct pur_row *const r = &p->row[i];
        const struct pur_trace *const t = &r->trace;
        const int latency = puc_clocks(t->read_open, t->read_close) - 6;
        accu_timing_check(result, latency < PUR_READ_FLOOR ? latency - PUR_READ_FLOOR : 0, 0, 0);

        /* The quiet reference and the reply can be displaced from
           their serial slots by one bridge beat at either endpoint. */
        const int close_delta = puc_clocks(t->reference, t->read_close);
        const int phase = (close_delta + PUR_CLOSE_SKEW) % PUR_PERIOD - PUR_CLOSE_SKEW;
        accu_timing_check(result, phase, -PUR_CLOSE_SKEW, PUR_CLOSE_SKEW);
        if (r->mode == PUR_REST)
            continue;

        /* Use the earliest possible end of the write. Recovery gates
           entry to the read service, which still takes its own clocks.
           A late opening or an extra serial period can only add time. */
        const struct puc_edges *const e = &t->edge;
        const uint32_t ready_lo = (int32_t)(e->idle_lo - e->irq_lo) < 0 ? e->irq_lo : e->idle_lo;
        const int after_write = 2 * (t->read_close[0] - ready_lo) + puc_half(t->read_close);
        const int floor = PUR_WRITE_RECOVERY + PUR_READ_FLOOR;
        accu_timing_check(result, after_write < floor ? after_write - floor : 0, 0, 0);
    }
}

static PUR_TEXT void si_upload_read_scope(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    accu_probe_save_video();
    volatile struct si_scratch *const work = uncached_scratch();
    if (!claim_si_at(result, work, release_si_and_restore_video))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    struct pur_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    *p = (struct pur_packet){
        .magic = PUR_MAGIC, .version = 1, .stride = sizeof p->row[0], .expected = PUR_ROWS,
        .code = PUC_CODE, .read_pc = PUC_CODE + 4 * (pur_read - pur_image), .address = 0xbfc007c4,
        .elapsed = count_now(), .initial_status = si[SI_STATUS], .initial_mi = *mi_irq,
    };
    volatile const uint32_t *const ri = (void *)0xa4700010u;
    p->ri_before = *ri;
    const size_t bytes = 4 * (pur_end - pur_image);
    if (bytes > PUC_CODE_BYTES || !(p->ri_before & SIR_RI_ENABLE) ||
        !accu_probe_quiet_ntsc_video() || !accu_rdp_entry_phase(&p->origin)) {
        p->flags |= OWNER_SETUP;
        goto finish;
    }

    accu_install_code((void *)PUC_CODE, pur_image, bytes);
    struct pur_trace *const live = (void *)ACCU_SCRATCH(si_upload_trace);
    for (unsigned visit = 0; visit < 2; ++visit) {
        for (unsigned i = 0; i < PUR_ARMS; ++i) {
            const unsigned slot = visit ? PUR_ARMS - 1 - i : i;
            struct pur_row *const r = &p->row[p->complete++];
            *r = (struct pur_row){
                .mode = slot % PUR_MODES, .dwell = SIR_PERIOD * pur_dwell[slot / (PUR_MODES * PUR_PHASES)],
                .phase = pur_phase[slot / PUR_MODES % PUR_PHASES], .reverse = visit,
            };
            for (unsigned word = 0; word < WORDS; ++word)
                work->packet[word] = pur_packet_word(word, r->mode == PUR_REST);
            if (!upload_packet()) {
                r->flags |= OWNER_SETUP;
                goto finish;
            }
            if (r->mode == PUR_UPLOAD)
                work->packet[1] = SI_POSTED_TAG;
            si[SI_DRAM] = physical(work->packet);
            fence();
            *live = (struct pur_trace){0};
            /* The shared edge sampler reserves a zero upper tap for an
               unobserved edge. Keep this visit away from Count rollover. */
            while (count_now() >= UINT32_MAX - 0x10000u)
                ;
            const unsigned fault = ((pur_runner *)PUC_CODE)(live, r->mode, r->dwell, r->phase);
            r->trace = *live;
            if (fault) {
                r->flags |= OWNER_DIRECT;
                goto finish;
            }
            r->flags = pur_check(r, p->initial_status & SI_ERROR);
            if (r->flags)
                goto finish;
            for (unsigned word = 0; word < WORDS; ++word)
                if (pif_ram[word] != pur_packet_word(word, true))
                    r->flags |= OWNER_WORDS;
            if (r->flags)
                goto finish;
        }
    }
finish:
    p->ri_after = *ri;
    p->elapsed = count_now() - p->elapsed;
    for (unsigned i = 0; i < p->complete; ++i)
        p->flags |= p->row[i].flags;
    if (p->complete != p->expected || ((p->ri_before ^ p->ri_after) & ~SIR_RI_BANK))
        p->flags |= OWNER_SETUP;
    if (changed_packet) {
        if (!wait_idle() || !accu_si_restore_idle_packet(work->saved)) {
            p->flags |= OWNER_WR64B;
        } else {
            bool restored = true;
            for (unsigned word = 0; word < WORDS; ++word)
                restored &= pif_ram[word] == work->saved[word];
            if (restored)
                changed_packet = false;
            else
                p->flags |= OWNER_WR64B;
        }
    }
    accu_exact(result, p->flags, 0);
    if (!p->flags) {
        pur_score(result, p);
        if (accu_outside(result))
            p->flags |= OWNER_TIMING;
    }
    accu_probe_capture(SI_COMPLETION_OWNER, p, offsetof(struct pur_packet, row) + p->complete * sizeof p->row[0]);
}

#undef PUR_TEXT
#undef PUR_DATA
