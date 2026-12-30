/* One-shot counterpart to the SPT1 poll train. Each visit runs the
   original guard and store path, then takes one register sample. */
#include "si_sample_aperture.h"

#define SSA_TEXT __attribute__((noipa, section(".text.accu64.after_scopes.final.310.si_sample_aperture")))
#define SSA_DATA __attribute__((section(".rodata.accu64.after_scopes.final.310.si_sample_aperture")))

enum {
    SSA_MAGIC = 0x53534131, /* SSA1 */
    SSA_HISTORIES = 2, SSA_PLACES = 2, SSA_READERS = 2, SSA_MODES = 2,
    SSA_AGES = 28, SSA_VISITS = 2, SSA_SWEEP = SSA_AGES * SSA_MODES,
    SSA_CELLS = SSA_HISTORIES * SSA_PLACES * SSA_READERS * SSA_SWEEP,
    SSA_ROWS = SSA_VISITS * SSA_CELLS,
    SSA_BAD_BOUNDARY = 128, SSA_BAD_DURATION = 256, SSA_BAD_TRANSITION = 512,
    SSA_PREFIX = offsetof(struct sfo_packet, rows) + sizeof(struct sfo_row) *
                 (SFO_SHAPES * (SFO_PHASES / 2) * SFO_CONSUMERS * (1 + SFO_COMPACT_GAPS)) +
                 sizeof(struct sfe_packet) + sizeof(struct spt_packet),
};
struct ssa_row {
    uint32_t gate;
    struct spt_row shot;
};
struct ssa_packet {
    uint32_t magic, version, profile, expected, count, stride, flags, origin;
    uint32_t worker, store, cached, imem, original, guard, status, vi[2];
    struct ssa_row rows[SSA_ROWS];
};
extern const uint32_t spt_store_publish[], ssa_tail[], ssa_end[], ssa_body[], ssa_body_end[];

_Static_assert(sizeof(struct ssa_row) == 204 && offsetof(struct ssa_packet, rows) == 68 &&
               SSA_PREFIX + sizeof(struct ssa_packet) + sizeof(struct sfe_sp_save) <= ACCU_probe_packet_BYTES &&
               (SFE_BODY_OFFSET & 31) == 0 && (SPT_IMEM & 31) == 0 &&
               4 * SSA_BODY_WORDS <= 32 &&
               (SPT_IMEM & 0xfff) + 4 * SSA_BODY_WORDS <= 0x1000,
               "SSA1 packet and halted IMEM bounds");

static SSA_TEXT void ssa_capture(struct accu_result *result)
{
    (void)result;
    const uint8_t *const raw = ACCU_SCRATCH(probe_packet);
    const struct sfo_packet *const overlap = (const void *)raw;
    const size_t a = offsetof(struct sfo_packet, rows) + overlap->count * sizeof *overlap->rows;
    const struct sfe_packet *const fetch = (const void *)(raw + a);
    const size_t b = sfe_packet_bytes(fetch);
    const struct spt_packet *const poll = (const void *)(raw + a + b);
    const size_t c = spt_bytes(poll);
    const struct ssa_packet *const shot = (const void *)(raw + a + b + c);
    accu_probe_capture(SSF_ID, raw, a + b + c + offsetof(struct ssa_packet, rows) +
                       shot->count * sizeof shot->rows[0]);
}

static SSA_TEXT unsigned ssa_center(unsigned place, unsigned history)
{
    return 2 * ((place ? 834 : 875) + 192 * history);
}

static SSA_TEXT unsigned ssa_age(unsigned index, unsigned history, unsigned place)
{
    /* Two earlier cuts a 48-Count serial period apart sample the raw
       state before the dense edge sweep. Both readers retain the
       original gates through the late slot. Each visit takes one read. */
    static const int16_t offsets[SSA_AGES] SSA_DATA = {
        -240, -144, -64, -32, -16, -8, -7, -6, -5, -4, -3, -2, -1, 0, 1,
        2, 3, 4, 5, 6, 7, 8, 9, 10, 48, 96, 112, 160,
    };
    return ssa_center(place, history) + offsets[index];
}

static SSA_TEXT void ssa_check(struct ssa_row volatile *row, uint32_t error, uint32_t guard)
{
    struct spt_row volatile *const r = &row->shot;
    const struct spt_sample volatile *const s = &r->s;
    const uint32_t age = (r->arm & 1) ? SPT_RECENT_AGE : SPT_QUIET_AGE;
    const uint32_t offer_half = s->offer[1] - s->offer[0] - 1;
    const uint32_t shot_half = s->stamps[1] - s->stamps[0] - 1;
    const uint32_t opening = 2 * (s->stamps[0] - s->offer[0]) + shot_half - offer_half;
    uint32_t clocks;
    if (!s->done || !accu_count_phase_cycles(s->stamps, &clocks) ||
        opening != row->gate || offer_half > 1 || s->offer[2] - s->offer[0] != 3 ||
        s->store_close - s->offer[2] > 3 || s->guard[2] - s->guard[0] != 3 ||
        s->offer[0] - s->guard[0] != age || s->offer[1] - s->offer[0] != s->guard[1] - s->guard[0]) {
        r->flags |= SFE_BAD_PHASE;
        return;
    }
    r->clocks = clocks;
    r->phase = (2 * ((s->stamps[0] - s->origin) % 3) + shot_half) % 6;

    /* SPT1 projects the quiet refresh opportunity if the public BANK
       bit is steady through its window. Record which reference held. */
    const uint32_t projected = s->edge_seen ? 0 : 2 * RCS_PERIOD;
    if (s->edge[1] - s->edge[0] > 128 || s->offer[0] - s->edge[1] - projected < 128 ||
        s->stamps[5] - s->edge[0] - projected > RCS_PERIOD || s->ri[0] != s->ri[1] ||
        !(s->ri[0] & SSF_REFRESH) || ((r->arm & 1) && (!s->edge_seen || !(s->ri[0] & SSF_BANK))))
        r->flags |= SFE_BAD_RI;

    if (s->guard_value != guard || s->values[0] != s->values[1] ||
        s->poll_stamps[0] - s->stamps[2] > s->stamps[3] - s->stamps[2] ||
        s->poll_stamps[1] - s->poll_stamps[0] > s->stamps[3] - s->poll_stamps[0])
        r->flags |= SFE_BAD_BODY;
    const uint32_t value = s->values[0];
    if ((r->arm & 2) ? (!r->posted && (value & MI_SI)) :
        ((value & SI_ERROR) != error || (!r->posted && (value & (SI_BUSY | SI_INTERRUPT)))))
        r->flags |= SFE_BAD_SI;
}

static SSA_TEXT void ssa_visit(volatile struct ssa_packet *p, unsigned visit, unsigned cell)
{
    const bool posted = cell % SSA_MODES;
    const unsigned index = cell / SSA_MODES % SSA_AGES;
    const unsigned reader = cell / (SSA_MODES * SSA_AGES) % SSA_READERS;
    const unsigned history = cell / (SSA_MODES * SSA_AGES * SSA_READERS) % SSA_HISTORIES;
    const unsigned place = cell / (SSA_MODES * SSA_AGES * SSA_READERS * SSA_HISTORIES);
    const uintptr_t pc = place ? SPT_IMEM : sfe_pc[SFE_CACHED];
    struct ssa_row volatile *const row = &p->rows[p->count++];
    struct spt_row volatile *const r = &row->shot;
    *row = (struct ssa_row){
        .gate = ssa_age(index, history, place),
        .shot = {.visit = visit, .place = place, .posted = posted, .arm = 2 * reader + history,
                 .s = {.pc = pc, .origin = p->origin, .payload = p->original ^ 0x572c903a}},
    };
    ssf_patch((spt_store - spt_image) * 4, posted ? spt_store[0] : 0);
    changed_packet = posted;
    const unsigned control = row->gate << SSA_GATE_SHIFT | SPT_LOOP |
                             (history ? SPT_RECENT : 0) | (reader ? SSA_MI : 0);
    ((spt_worker *)ACCU_SCRATCH(ssf_code))(&r->s, control);
    const uint32_t error = p->status & SI_ERROR;
    ssa_check(row, error, p->guard);
    spt_retire(r, p->original, error);
}

static SSA_TEXT unsigned ssa_read_clocks(unsigned place, bool mi, unsigned phase)
{
    static const uint8_t clocks[SSA_PLACES][SSA_READERS][3] SSA_DATA = {
        {{31, 32, 31}, {21, 21, 20}},
        {{204, 203, 202}, {195, 194, 193}},
    };
    return clocks[place][mi][phase % 3];
}

static SSA_TEXT unsigned ssa_grade_sweep(struct accu_result *result, volatile struct ssa_row *rows)
{
    const bool mi = rows->shot.arm & 2;
    const unsigned history = rows->shot.arm & 1;
    const unsigned place = rows->shot.place;
    const int32_t center = ssa_center(place, history);
    const int32_t earliest = center - 16, latest = center + 112;
    const int32_t deadline = (mi ? 888 : 884) + 192 * history;
    int32_t first = INT32_MAX, last = 0;
    volatile struct spt_row *witness = NULL;
    unsigned flags = 0;

    for (unsigned i = 0; i < SSA_SWEEP; ++i) {
        volatile struct ssa_row *const row = &rows[i];
        volatile struct spt_row *const r = &row->shot;
        const uint32_t expected = ssa_read_clocks(place, mi, r->phase);
        accu_timing_check(result, r->clocks, expected, expected);
        if (r->clocks != expected)
            r->flags |= SSA_BAD_DURATION;
        if (r->posted) {
            const bool terminal = mi ? r->s.values[0] & MI_SI : !(r->s.values[0] & SI_BUSY);
            const int32_t lo = terminal ? earliest : 0, hi = terminal ? INT32_MAX : latest;
            accu_timing_check(result, row->gate, lo, hi);
            if ((int32_t)row->gate < lo || (int32_t)row->gate > hi)
                r->flags |= SSA_BAD_BOUNDARY;
            const int32_t age = r->s.poll_stamps[0] - r->s.store_close;
            last = age > last ? age : last;
            if (terminal && age < first) {
                first = age;
                witness = r;
            }
        }
        flags |= r->flags;
    }

    /* Find the leading edge of the complete, phase-gated sweep using
       the inner pre-LW tap. Individual positions can miss the first
       serial slot. Apply the bound independently in each sweep order. */
    accu_timing_check(result, 2 * (witness ? first : last), 0, 2 * deadline);
    if (!witness || first > deadline) {
        if (witness)
            witness->flags |= SSA_BAD_TRANSITION;
        flags |= SSA_BAD_TRANSITION;
    }
    return flags;
}

static SSA_TEXT void ssa_grade(struct accu_result *result, volatile struct ssa_packet *p)
{
    accu_exact(result, p->flags, 0);
    if (p->flags)
        return;
    for (unsigned i = 0; i < p->count; i += SSA_SWEEP)
        p->flags |= ssa_grade_sweep(result, &p->rows[i]);
}

static SSA_TEXT void ssa_run(struct accu_result *result, volatile struct ssa_packet *p,
                             uint32_t origin, uint32_t original, uint32_t status)
{
    data_cache_hit_writeback_invalidate(CachedAddr((const void *)p), sizeof *p);
    memset((void *)p, 0, offsetof(struct ssa_packet, rows));
    p->magic = SSA_MAGIC;
    p->version = 3;
    p->profile = SFE_SCOPE;
    p->expected = SSA_ROWS;
    p->stride = sizeof p->rows[0];
    p->origin = origin;
    p->worker = SSF_CODE;
    p->store = SSF_CODE + (spt_store - spt_image) * 4;
    p->cached = sfe_pc[SFE_CACHED];
    p->imem = SPT_IMEM;
    p->original = original;
    p->guard = uncached_scratch()->saved[1];
    p->status = status;
    p->vi[0] = refresh_read(0xa4400000);
    p->vi[1] = refresh_read(0xa4400024);
    const uint32_t sp = refresh_read(0xa4040010), pc = refresh_read(0xa4080000), irq = *mi_irq & 1u;
    if (!(sp & 1) || accu_refresh_devices_busy() || (ssa_end - spt_image) * 4 > SFE_BODY_OFFSET ||
        ssa_body_end - ssa_body != SSA_BODY_WORDS) {
        p->flags = SFE_BAD_SETUP;
        accu_exact(result, p->flags, 0);
        return;
    }
    volatile struct sfe_sp_save *const save = sfe_saved_sp();
    volatile uint32_t *const imem = (void *)SPT_IMEM;
    for (unsigned i = 0; i < SSA_BODY_WORDS; ++i)
        save->words[1][i] = imem[i];
    save->count[0] = 0;
    save->count[1] = SSA_BODY_WORDS;
    save->active = true;
    for (unsigned i = 0; i < SSA_BODY_WORDS; ++i)
        imem[i] = ssa_body[i];
    fence();
    accu_install_code((void *)sfe_pc[SFE_CACHED], ssa_body, SSA_BODY_WORDS * 4);
    accu_install_code(ACCU_SCRATCH(ssf_code), spt_image, (ssa_end - spt_image) * 4);
    const unsigned publish = (spt_store_publish - spt_image) * 4;
    ssf_patch(publish, ssf_branch(publish, (ssa_tail - spt_image) * 4));
    ssf_patch(publish + 4, 0);
    for (unsigned visit = 0; visit < SSA_VISITS && !changed_packet; ++visit)
        for (unsigned i = 0; i < SSA_CELLS && !changed_packet; ++i) {
            ssa_visit(p, visit, visit ? SSA_CELLS - 1 - i : i);
            if (refresh_read(0xa4040010) != sp || refresh_read(0xa4080000) != pc ||
                (*mi_irq & 1u) != irq || accu_refresh_devices_busy())
                p->rows[p->count - 1].shot.flags |= SFE_BAD_SP;
            p->flags |= p->rows[p->count - 1].shot.flags;
        }
    const uint32_t volatile *const cached = UncachedAddr((const void *)sfe_pc[SFE_CACHED]);
    for (unsigned i = 0; i < SSA_BODY_WORDS; ++i)
        if (cached[i] != ssa_body[i] || imem[i] != ssa_body[i])
            p->flags |= SFE_BAD_BODY;
    sfe_restore_sp();
    if (p->count != SSA_ROWS)
        p->flags |= SFE_BAD_SETUP;
    ssa_grade(result, p);
}

#undef SSA_TEXT
#undef SSA_DATA
