#include "cpu/count_phase.h"
#include "rdp/rdp_test.h"
#include "uncached_train_primer_ivw_layout.h"

/* Extend the UTP1 row witness with an actual store/read gap sweep and
   a register-only primer control, using IVW1's physical primer and row. */
enum { IPR_MAGIC = 0x49505231, IPR_PHASES = 6, IPR_VISITS = 2, IPR_ARMS = 3, IPR_LENGTHS = 2 };
enum { IPR_LOCAL, IPR_SAME, IPR_REMOTE };
enum { IPR_SHAM, IPR_WITNESS_A, IPR_WITNESS_B };
static const uint16_t ipr_gaps[] = {0, 1, 2, 4, 8, 12, 16, IPR_DRAIN};
static const uint16_t ipr_controls[] = {0, 16, IPR_DRAIN};
static const uint16_t ipr_refresh_leads[] = {2796, 2810, 2824};
static const uint32_t ipr_ports[] = {IPR_STORE, IPR_STORE_SAME, IPR_STORE_OTHER};
enum {
    IPR_LOCAL_SHAPES = sizeof ipr_gaps / sizeof *ipr_gaps * IPR_LENGTHS,
    IPR_CONTROL_SHAPES = sizeof ipr_controls / sizeof *ipr_controls * IPR_LENGTHS,
    IPR_SHAPES = IPR_LOCAL_SHAPES + 2 * IPR_CONTROL_SHAPES + 2,
    IPR_ROWS = IPR_VISITS * IPR_PHASES * IPR_SHAPES * IPR_ARMS,
    IPR_REFRESH_SHAPES = 2 * sizeof ipr_refresh_leads / sizeof *ipr_refresh_leads,
    IPR_REFRESH_ROWS = IPR_VISITS * IPR_PHASES * IPR_REFRESH_SHAPES * IPR_ARMS,
};

struct ipr_trace {
    uint32_t store, witness, gate_phase, origin, ri[2], edge[2], gate;
    uint32_t stamp[9], witness_stamp[6];
    uint32_t primer_word, witness_word, reset[2], ri_after[3];
};
struct ipr_row {
    struct ipr_trace trace;
    uint32_t visit, placement, stores, gap, arm, phase, flags;
    uint32_t combined, direct, witness_clocks, backing[IPR_STORES];
};
struct ipr_packet {
    uint32_t magic, version, expected, count, flags, duration, stride;
    uint32_t code, primer_pc, witness_pc, primer, reset_local, reset_other, origin;
    struct bus quiet;
    struct ipr_row rows[];
};
extern const uint32_t ipr_image[], ipr_runway[], ipr_load[], ipr_witness[], ipr_end[];
extern const uint32_t ipr_stores[], ipr_open[], ipr_sham[];
typedef void ipr_sampler(struct ipr_trace *, void *);

_Static_assert(sizeof(struct ipr_trace) == IPR_TRACE_BYTES && offsetof(struct ipr_trace, edge) == IPR_EDGE &&
               offsetof(struct ipr_trace, stamp) == IPR_STAMP && offsetof(struct ipr_trace, witness_stamp) == IPR_WITNESS_STAMP &&
               offsetof(struct ipr_trace, ri_after) == IPR_RI_AFTER && sizeof(struct ipr_row) == 180 &&
               offsetof(struct ipr_packet, rows) == 88 &&
               sizeof(struct ipr_packet) + IPR_ROWS * sizeof(struct ipr_row) <= ACCU_probe_packet_BYTES,
               "IPR1 shared sampler and wire layout");
_Static_assert((IPR_STORE >> 20) == (IPR_PRIMER >> 20) && (IPR_STORE >> 11) != (IPR_PRIMER >> 11) &&
               (IPR_STORE_SAME >> 11) == (IPR_PRIMER >> 11) && (IPR_STORE_OTHER >> 20) != (IPR_PRIMER >> 20) &&
               (IPR_RESET_LOCAL >> 11) == (IPR_STORE >> 11) && (IPR_RESET_OTHER >> 20) == (IPR_STORE_OTHER >> 20) &&
               (IPR_RESET_OTHER >> 11) != (IPR_STORE_OTHER >> 11), "IPR1 guarded row and bank placements");

static unsigned ipr_phase(const uint32_t stamp[3], uint32_t origin)
{
    return 2 * ((stamp[2] - origin) % 3) + stamp[1] - stamp[0] - 1;
}

static void ipr_select(struct ipr_row *r, unsigned cell, unsigned visit, uint32_t origin, bool near_refresh)
{
    const unsigned shapes = near_refresh ? IPR_REFRESH_SHAPES : IPR_SHAPES;
    const unsigned slot = (cell / IPR_ARMS) % shapes;
    r->visit = visit;
    r->arm = cell % IPR_ARMS;
    r->phase = cell / (IPR_ARMS * shapes);
    r->trace.gate = IPR_LEAD;
    if (near_refresh) {
        r->stores = slot % 2;
        r->trace.gate = ipr_refresh_leads[slot / 2];
    } else if (slot < IPR_LOCAL_SHAPES) {
        r->stores = slot % IPR_LENGTHS ? IPR_STORES : 1;
        r->gap = ipr_gaps[slot / IPR_LENGTHS];
    } else if (slot < IPR_SHAPES - 2) {
        const unsigned control = slot - IPR_LOCAL_SHAPES;
        r->placement = 1 + control / IPR_CONTROL_SHAPES;
        r->stores = control % IPR_LENGTHS ? IPR_STORES : 1;
        r->gap = ipr_controls[(control % IPR_CONTROL_SHAPES) / IPR_LENGTHS];
    } else {
        r->gap = slot == IPR_SHAPES - 1 ? IPR_DRAIN : 0;
    }
    const unsigned prefix = IPR_RUNWAY - r->gap - (r->stores ? r->stores : 1);
    r->trace.gate_phase = (r->phase + IPR_PHASES - (prefix + 1) % IPR_PHASES) % IPR_PHASES;
    r->trace.origin = origin;
    const uint32_t port = ipr_ports[r->placement];
    r->trace.store = port | 0x20000000u;
    r->trace.witness = (r->arm == IPR_WITNESS_B ? IPR_PRIMER + 16 : port + 32) | 0x20000000u;
}

static void ipr_install(const struct ipr_row *r)
{
    uint32_t image[ACCU_paced_wrap_code_BYTES / sizeof(uint32_t)];
    const unsigned bytes = 4 * (ipr_end - ipr_image);
    memcpy(image, ipr_image, bytes);
    const unsigned load = ipr_load - ipr_image;
    memcpy(image + load - r->gap - r->stores, ipr_stores, 4 * r->stores);
    if (r->gap >= IPR_OPEN_SLOTS)
        memcpy(image + load - IPR_OPEN_SLOTS, ipr_open, 4 * IPR_OPEN_SLOTS);
    if (r->arm == IPR_SHAM)
        image[load] = *ipr_sham;
    accu_install_code(CODE, image, bytes);
}

static void ipr_inspect(struct ipr_row *r, uint32_t metadata, unsigned lead, bool near_refresh)
{
    const struct ipr_trace *const t = &r->trace;
    const uint32_t *const all = t->stamp;
    const uint32_t elapsed[] = {all[0], all[1], all[2], all[6], all[7], all[8]};
    if (!(t->ri[1] & BANK) || (t->ri[0] ^ t->ri[1]) != BANK || ((t->ri[1] ^ metadata) & ~BANK) ||
        ((t->ri_after[1] ^ t->ri[1]) & ~(near_refresh ? (uint32_t)BANK : 0u)) ||
        t->edge[1] == t->edge[0] || t->edge[1] - t->edge[0] > 100 ||
        t->gate - t->edge[1] != lead || all[2] - t->gate > 60 ||
        t->witness_stamp[0] - all[8] < IPR_WITNESS_DELAY || t->witness_stamp[0] - all[8] > IPR_WITNESS_DELAY + 8 ||
        t->ri_after[2] - t->ri_after[0] > 80 || t->ri_after[2] - t->edge[0] >= (near_refresh ? 3500 : 1200) ||
        !accu_count_phase_cycles(elapsed, &r->combined) || !accu_count_phase_cycles(t->witness_stamp, &r->witness_clocks) ||
        ipr_phase(all, t->origin) != t->gate_phase || r->combined < IPR_RUNWAY + 3 || r->combined > IPR_RUNWAY + 220 ||
        r->witness_clocks > 160)
        r->flags |= BAD_PHASE;
    if (r->gap >= IPR_OPEN_SLOTS && !accu_count_phase_cycles(all + 3, &r->direct))
        r->flags |= BAD_PHASE;
    if (r->gap < IPR_OPEN_SLOTS && (all[3] || all[4] || all[5]))
        r->flags |= BAD_PHASE;

    const uint32_t store = ipr_ports[r->placement];
    const uint32_t expected = r->arm == IPR_SHAM ? 0 : seed(IPR_PRIMER);
    if (t->primer_word != expected || t->witness_word != seed(t->witness & ~0x20000000u) ||
        t->reset[0] != seed(IPR_RESET_OTHER) || t->reset[1] != seed(IPR_RESET_LOCAL))
        r->flags |= BAD_DATA;
    for (int word = -4; word < 12; ++word) {
        const uint32_t value = ram(store)[word];
        if (value != (word >= 0 && word < (int)r->stores ? UTP_STORE_VALUE : seed(store + word * 4)) ||
            ram(IPR_PRIMER)[word] != seed(IPR_PRIMER + word * 4))
            r->flags |= BAD_DATA;
        if (word >= 0 && word < IPR_STORES)
            r->backing[word] = value;
    }
}

static bool ipr_match(const struct ipr_row *a, const struct ipr_row *b)
{
    const struct ipr_trace *const x = &a->trace, *const y = &b->trace;
    return x->ri[1] == y->ri[1] &&
           x->stamp[2] - x->edge[1] <= y->stamp[2] - y->edge[0] &&
           y->stamp[2] - y->edge[1] <= x->stamp[2] - x->edge[0];
}

static int ipr_expected_excess(const struct ipr_row *r)
{
    /* In the quiet sweep two limits bound service. The zero-gap wait
       drops one clock per independent slot while stores are pending.
       The settled read has a page- and phase-specific floor. */
    static const uint8_t immediate[3][IPR_LENGTHS][3] = {
        {{54, 55, 55}, {101, 101, 102}},
        {{51, 52, 52}, {98, 98, 99}},
        {{59, 59, 60}, {105, 106, 106}},
    };
    static const uint8_t settled[3][3] = {{43, 44, 43}, {33, 33, 32}, {40, 41, 40}};
    const unsigned read_phase = (r->phase + r->gap + (r->stores ? r->stores : 1)) % 3;
    const int floor = settled[r->stores ? r->placement : IPR_REMOTE][read_phase];
    const int queued = r->stores ? immediate[r->placement][r->stores == IPR_STORES][r->phase % 3] - (int)r->gap : 0;
    return floor > queued ? floor : queued;
}

static unsigned ipr_hit_cost(const struct ipr_row *r, uint32_t origin)
{
    return ipr_phase(r->trace.witness_stamp, origin) % 3 == 1 ? 35 : 36;
}

static void ipr_score_quiet(struct accu_result *result, struct ipr_packet *p)
{
    const unsigned sham_clocks = IPR_RUNWAY + 3;
    for (unsigned i = 0; i < p->count; i += IPR_ARMS) {
        struct ipr_row *const first = &p->rows[i];
        const bool reverse = first->visit;
        struct ipr_row *const sham = &first[reverse ? 2 : 0];
        struct ipr_row *const a = &first[1];
        struct ipr_row *const b = &first[reverse ? 0 : 2];
        const unsigned phase = ipr_phase(a->trace.witness_stamp, p->origin) % 3;
        if (!ipr_match(sham, a) || !ipr_match(sham, b) || !ipr_match(a, b) ||
            phase != ipr_phase(b->trace.witness_stamp, p->origin) % 3) {
            a->flags |= BAD_PHASE;
            b->flags |= BAD_PHASE;
            p->flags |= BAD_PHASE;
            accu_exact(result, p->flags, 0);
            return;
        }
        const int extra = ipr_expected_excess(a);
        const int row_turn = a->placement == IPR_LOCAL ? 8 : 0;
        for (unsigned j = 0; j < IPR_ARMS; ++j) {
            struct ipr_row *const r = &first[j];
            const bool control = r->arm == IPR_SHAM;
            const unsigned witness = ipr_hit_cost(r, p->origin) + (r->arm == IPR_WITNESS_A ? row_turn : 0);
            const unsigned combined = control ? sham_clocks : sham_clocks + extra;
            const unsigned direct = r->gap >= IPR_OPEN_SLOTS ? combined - IPR_RUNWAY : 0;
            accu_timing_check(result, r->combined, combined, combined);
            accu_timing_check(result, r->witness_clocks, witness, witness);
            if (r->gap >= IPR_OPEN_SLOTS)
                accu_timing_check(result, r->direct, direct, direct);
            if (r->combined != combined || r->witness_clocks != witness || r->direct != direct)
                r->flags |= BAD_TIMING;
        }
        const int contrast = (int)a->witness_clocks - (int)b->witness_clocks;
        accu_timing_check(result, contrast, row_turn, row_turn);
    }
    if (accu_outside(result))
        p->flags |= BAD_TIMING;
}

static void ipr_score_refresh(struct accu_result *result, struct ipr_packet *p)
{
    for (unsigned i = 0; i < p->count; i += IPR_ARMS) {
        struct ipr_row *const first = &p->rows[i];
        const bool reverse = first->visit;
        const struct ipr_row *const sham = &first[reverse ? 2 : 0];
        struct ipr_row *const a = &first[1];
        struct ipr_row *const b = &first[reverse ? 0 : 2];
        if (!ipr_match(sham, a) || !ipr_match(sham, b) || !ipr_match(a, b)) {
            a->flags |= BAD_PHASE;
            b->flags |= BAD_PHASE;
            p->flags |= BAD_PHASE;
            accu_exact(result, p->flags, 0);
            return;
        }
        /* The BANK projection overlaps some requests. Grade the fixed
           sham, the settled row and a service band that includes quiet
           responses when the read finishes before refresh. */
        const unsigned lead = a->trace.gate - a->trace.edge[1];
        const unsigned high = lead == ipr_refresh_leads[0] ? 156 : lead == ipr_refresh_leads[1] ? 140 : 114;
        for (unsigned j = 0; j < IPR_ARMS; ++j) {
            struct ipr_row *const r = &first[j];
            const unsigned witness = ipr_hit_cost(r, p->origin) + (r->arm == IPR_WITNESS_A ? 8 : 0);
            const int32_t extra = (int32_t)r->combined - (IPR_RUNWAY + 3);
            const int32_t lo = r->arm == IPR_SHAM ? 0 : 32;
            const int32_t hi = r->arm == IPR_SHAM ? 0 : (int32_t)high;
            accu_timing_check(result, extra, lo, hi);
            accu_timing_check(result, r->witness_clocks, witness, witness);
            if (extra < lo || extra > hi || r->witness_clocks != witness)
                r->flags |= BAD_TIMING;
        }
    }
    if (accu_outside(result))
        p->flags |= BAD_TIMING;
}

void accu_index_primer_test(struct accu_result *result, unsigned id, bool near_refresh)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    const uint32_t start = TICKS_READ();
    struct ipr_packet *const p = UncachedAddr(ACCU_SCRATCH(probe_packet));
    const unsigned expected = near_refresh ? IPR_REFRESH_ROWS : IPR_ROWS;
    accu_probe_clear_buffers(ACCU_SCRATCH(probe_packet), sizeof *p + expected * sizeof(struct ipr_row));
    *p = (struct ipr_packet){.magic = IPR_MAGIC, .version = near_refresh ? 2 : 1, .expected = expected,
        .stride = sizeof(struct ipr_row), .code = (uintptr_t)CODE,
        .primer_pc = (uintptr_t)CODE + 4 * (ipr_load - ipr_image),
        .witness_pc = (uintptr_t)CODE + 4 * (ipr_witness - ipr_image),
        .primer = IPR_PRIMER, .reset_local = IPR_RESET_LOCAL, .reset_other = IPR_RESET_OTHER};
    uint32_t origin;
    if (accu_refresh_devices_busy() || 4 * (ipr_end - ipr_image) > ACCU_paced_wrap_code_BYTES ||
        ipr_load - ipr_runway != IPR_RUNWAY || !accu_probe_quiet_ntsc_video() || !accu_rdp_entry_phase(&origin)) {
        p->flags |= BAD_SETUP;
        goto done;
    }
    p->origin = origin;
    p->quiet = snapshot();
    if (!quiet(&p->quiet) || !(p->quiet.ri & REFRESH)) {
        p->flags |= BAD_SETUP;
        goto done;
    }
    prepare(IPR_RESET_LOCAL);
    prepare(IPR_RESET_OTHER);
    const unsigned cells = expected / IPR_VISITS;
    for (unsigned visit = 0; visit < IPR_VISITS; ++visit)
        for (unsigned i = 0; i < cells; ++i) {
            struct ipr_row *const r = &p->rows[p->count++];
            *r = (struct ipr_row){0};
            ipr_select(r, visit ? cells - 1 - i : i, visit, origin, near_refresh);
            ipr_install(r);
            prepare(ipr_ports[r->placement]);
            prepare(IPR_PRIMER);
            const unsigned lead = r->trace.gate;
            ((ipr_sampler *)CODE)(&r->trace, CODE);
            ipr_inspect(r, p->quiet.ri, lead, near_refresh);
            p->flags |= r->flags;
        }
    const struct bus settled = snapshot();
    if (!quiet(&settled) || ((settled.ri ^ p->quiet.ri) & ~BANK))
        p->flags |= BAD_SETUP;

done:
    p->duration = TICKS_READ() - start;
    accu_exact(result, p->flags, 0);
    if (!p->flags) {
        if (near_refresh)
            ipr_score_refresh(result, p);
        else
            ipr_score_quiet(result, p);
    }
    accu_probe_capture(id, p, sizeof *p + p->count * sizeof(struct ipr_row));
}
