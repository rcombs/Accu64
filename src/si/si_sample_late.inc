#include "si_sample_late_layout.h"

#define SSL_TEXT __attribute__((noipa, section(".text.accu64.after_scopes.final.312.si_sample_late")))
#define SSL_DATA __attribute__((section(".rodata.accu64.after_scopes.final.312.si_sample_late")))

enum {
    SSL_MAGIC = 0x53534c31, /* SSL1 */
    SSL_FORWARD = 4, SSL_REVERSE = 5, SSL_PERIOD = 96,
    SSL_ACTIVE = 0, SSL_WIRE, SSL_SHAM, SSL_DRAINED, SSL_PAIR,
    SSL_STATUS = 0, SSL_MI, SSL_READERS, SSL_PLACES = 2,
    SSL_BAD_STATE = 128, SSL_BAD_CLOCKS = 256,
    SSL_EARLY = 1, SSL_LATE = 2, SSL_CROSS = 3,
    SSL_PUBLIC_MARGIN = 12, SSL_WIRE_SKEW = 6,
    SSL_CACHED_OFFSET = SSF_OVERLAP_CODE_BYTES - 32,
};
static const uint8_t ssl_phases[] SSL_DATA = {0, 1, 2, 3, 20, 44, 46, 47, 48, 49, 72, 95};
static const int16_t ssl_offsets[] SSL_DATA = {
    -128, -64, -6, -5, -4, -3, -2, -1, 0, 1, 2, 3, 4, 5, 6, 48, 94, 96, 98, 160,
};
static const uint16_t ssl_pilot_offsets[] SSL_DATA = {112, 160, 256};
enum {
    SSL_SHOTS = sizeof ssl_offsets / sizeof ssl_offsets[0],
    SSL_PILOTS = sizeof ssl_pilot_offsets / sizeof ssl_pilot_offsets[0],
    SSL_GROUP = SSL_SHOTS + SSL_PILOTS + 2,
    SSL_ROWS = SSL_PERIOD + sizeof ssl_phases * SSL_READERS * SSL_PLACES * SSL_GROUP,
};

struct ssl_row {
    uint16_t gate;
    uint8_t issue, place, reader, mode, phase, classification;
    uint32_t flags, clocks, wire_slot, word, restored, restored_mi;
    struct spt_sample s;
};
struct ssl_packet {
    uint32_t magic, version, profile, count, stride, expected, flags, origin;
    uint32_t worker, store, cached, imem, original, guard, status, vi[2];
    struct ssl_row rows[SSL_ROWS];
};

extern const uint32_t spt_offer_gate[], ssa_trace[], ssl_offer[], ssl_after_store[], ssl_after_read[], ssl_end[];

_Static_assert(offsetof(struct ssl_packet, rows) == 68 && sizeof(struct ssl_row) == 192 &&
               sizeof(struct ssl_packet) + sizeof(struct sfe_sp_save) <= ACCU_probe_packet_BYTES &&
               (SSL_CACHED_OFFSET & 31) == 0 && (SPT_IMEM & 31) == 0 && SSA_BODY_WORDS * 4 <= 32,
               "SSL1 trace and fixed code placement");

static SSL_TEXT void ssl_capture(struct accu_result *result)
{
    (void)result;
    const struct ssl_packet *const p = (const void *)ACCU_SCRATCH(probe_packet);
    accu_probe_capture(SSF_ID, p, offsetof(struct ssl_packet, rows) + p->count * sizeof p->rows[0]);
}

static SSL_TEXT bool ssl_is_posted(unsigned mode)
{
    return mode == SSL_ACTIVE || mode == SSL_WIRE || mode == SSL_PAIR;
}

static SSL_TEXT unsigned ssl_half(const volatile uint32_t stamps[3])
{
    return stamps[1] - stamps[0] - 1;
}

static SSL_TEXT void ssl_wire_slot(volatile struct ssl_row *r)
{
    /* PXR1 projects CPU-visible write completion onto a half-period
       after the guard's 48-Count grid. Include its guard/endpoint
       uncertainty and the unknown half of the two poll taps. */
    const volatile struct spt_sample *const s = &r->s;
    if (!s->returned)
        return;
    const int half = ssl_half(s->guard);
    const int lo = 2 * (int)(s->returned - s->guard[0]) - half - SSL_WIRE_SKEW;
    const int hi = 2 * (int)(s->post[2] - s->guard[0]) - half + 1 + SSL_WIRE_SKEW;
    const int first = (lo - SSL_PERIOD / 2 + SSL_PERIOD - 1) / SSL_PERIOD;
    const int last = (hi - SSL_PERIOD / 2) / SSL_PERIOD;
    if (first == last)
        r->wire_slot = first;
}

static SSL_TEXT unsigned ssl_grade_state(volatile struct ssl_row *r, uint32_t error)
{
    const volatile struct spt_sample *const s = &r->s;
    const unsigned watched = SI_BUSY | SI_ERROR | SI_INTERRUPT;
    const bool mi = r->reader == SSL_MI;
    const bool observed = mi ? !!(s->values[0] & MI_SI) : !(s->values[0] & SI_BUSY);
    if (!mi && (s->values[0] & SI_ERROR) != error)
        return SFE_BAD_SI;
    if (!ssl_is_posted(r->mode))
        return (mi ? observed : !observed || (s->values[0] & SI_INTERRUPT)) ? SSL_BAD_STATE : 0;

    /* These ordering witnesses belong to the same SW as the primary
       read. Leave time for independent local delivery on either side.
       A first idle sample after the read cannot prove a late read. */
    if (s->returned && (s->values[2] & (SI_BUSY | SI_INTERRUPT)) == SI_BUSY &&
        (int32_t)(s->returned - s->poll_stamps[1]) >= SSL_PUBLIC_MARGIN) {
        r->classification = SSL_EARLY;
        return observed ? SSL_BAD_STATE : 0;
    }
    if (r->mode == SSL_PAIR && (s->pre[1] & watched) == (error | SI_INTERRUPT) &&
        (int32_t)(s->poll_stamps[0] - s->pre[2]) >= SSL_PUBLIC_MARGIN) {
        r->classification = SSL_LATE;
        return observed ? 0 : SSL_BAD_STATE;
    }
    r->classification = SSL_CROSS;
    return 0;
}

static SSL_TEXT unsigned ssl_check(volatile struct ssl_row *r, const volatile struct ssl_packet *p)
{
    const volatile struct spt_sample *const s = &r->s;
    const unsigned a = ssl_half(s->guard), b = ssl_half(s->offer), c = ssl_half(s->stamps);
    uint32_t clocks;
    if (!s->done || !accu_count_phase_cycles(s->stamps, &clocks) ||
        a > 1 || b > 1 || c > 1 || s->guard[2] - s->guard[0] != 3 || s->offer[2] - s->offer[0] != 3 ||
        2 * (s->offer[0] - s->guard[0]) + b - a != 2 * SPT_QUIET_AGE + r->issue ||
        2 * (s->stamps[0] - s->offer[0]) + c - b != r->gate || s->store_close - s->offer[2] > 3)
        return SFE_BAD_PHASE;
    r->phase = (2 * ((s->stamps[0] - s->origin) % 3) + c) % 6;
    r->clocks = clocks;
    unsigned flags = clocks == ssa_read_clocks(r->place, r->reader == SSL_MI, r->phase) ? 0 : SSL_BAD_CLOCKS;
    const uint32_t projected = s->edge_seen ? 0 : 2 * RCS_PERIOD;
    if (s->edge[1] - s->edge[0] > 128 || s->offer[0] - s->edge[1] - projected < 128 ||
        s->post[2] - s->edge[0] - projected > RCS_PERIOD - 128 || s->ri[0] != s->ri[1] || !(s->ri[0] & SSF_REFRESH))
        flags |= SFE_BAD_RI;
    if (s->guard_value != p->guard || s->values[0] != s->values[1] ||
        s->poll_stamps[0] - s->stamps[2] > s->stamps[3] - s->stamps[2] ||
        s->poll_stamps[1] - s->poll_stamps[0] > s->stamps[3] - s->poll_stamps[0] ||
        s->post[0] - s->stamps[3] > 4096 || s->post[2] - s->post[0] > 32)
        flags |= SFE_BAD_BODY;
    if (s->returned && (!(s->values[2] & SI_BUSY) || s->returned - s->stamps[3] > 4096 ||
        s->poll_stamps[2] - s->returned > 32 || s->post[0] - s->poll_stamps[2] > 4096))
        flags |= SFE_BAD_BODY;
    if (r->mode == SSL_PAIR && (s->pre[0] - s->store_close > 4096 ||
        s->pre[2] - s->pre[0] > 32 || s->stamps[0] - s->pre[2] > 4096))
        flags |= SFE_BAD_BODY;

    const bool posted = ssl_is_posted(r->mode);
    const unsigned expected = (p->status & SI_ERROR) | (posted ? SI_INTERRUPT : 0);
    if ((s->post[1] & (SI_BUSY | SI_ERROR | SI_INTERRUPT)) != expected ||
        (r->mode == SSL_WIRE && (!(s->values[0] & SI_BUSY) || !s->returned)))
        flags |= SFE_BAD_SI;
    ssl_wire_slot(r);
    return flags | ssl_grade_state(r, p->status & SI_ERROR);
}

static SSL_TEXT void ssl_retire(volatile struct ssl_row *r, const volatile struct ssl_packet *p)
{
    if (ssl_is_posted(r->mode)) {
        if (!wait_completion()) {
            r->flags |= SFE_BAD_SI;
            return;
        }
        acknowledge();
    }
    r->restored = si[SI_STATUS];
    r->restored_mi = *mi_irq;
    r->word = pif_ram[0];
    if ((r->restored & (SI_BUSY | SI_ERROR | SI_INTERRUPT)) != (p->status & SI_ERROR) ||
        (r->restored_mi & MI_SI))
        r->flags |= SFE_BAD_SI;
    for (unsigned i = 0; i < WORDS; ++i)
        if (pif_ram[i] != uncached_scratch()->saved[i]) {
            r->flags |= SFE_BAD_PACKET;
            return;
        }
    changed_packet = false;
}

static SSL_TEXT void ssl_case(volatile struct ssl_row *r, unsigned cell)
{
    if (cell < SSL_PERIOD) {
        r->issue = cell;
        r->gate = 1504 - cell;
        r->mode = SSL_WIRE;
        return;
    }
    cell -= SSL_PERIOD;
    const unsigned test = cell % SSL_GROUP;
    cell /= SSL_GROUP;
    r->reader = cell % SSL_READERS;
    cell /= SSL_READERS;
    r->place = cell % SSL_PLACES;
    r->issue = ssl_phases[cell / SSL_PLACES];
    int offset = 160;
    if (test < SSL_SHOTS) {
        r->mode = SSL_ACTIVE;
        offset = ssl_offsets[test];
    } else if (test < SSL_SHOTS + SSL_PILOTS) {
        r->mode = SSL_PAIR;
        offset = ssl_pilot_offsets[test - SSL_SHOTS];
    } else {
        r->mode = test == SSL_SHOTS + SSL_PILOTS ? SSL_SHAM : SSL_DRAINED;
    }
    /* Anchor the read axis to the guard. Advancing SW does not move
       the requested window for the independent reader. */
    r->gate = ssa_center(r->place, 0) + offset - r->issue;
}

static SSL_TEXT void ssl_visit(volatile struct ssl_packet *p, unsigned cell)
{
    volatile struct ssl_row *const r = &p->rows[p->count++];
    *r = (struct ssl_row){0};
    ssl_case(r, cell);
    const bool posted = ssl_is_posted(r->mode);
    if (r->mode == SSL_DRAINED) {
        changed_packet = true;
        *(volatile uint32_t *)pif_ram = p->original;
        fence();
        if (!wait_completion()) {
            r->flags = SFE_BAD_SI;
            return;
        }
        acknowledge();
        if ((si[SI_STATUS] & (SI_BUSY | SI_ERROR | SI_INTERRUPT)) != (p->status & SI_ERROR) || (*mi_irq & MI_SI)) {
            r->flags = SFE_BAD_SI;
            return;
        }
        changed_packet = false;
        r->s.values[3] = count_now();
    }
    r->s.pc = r->place ? p->imem : p->cached;
    r->s.origin = p->origin;
    r->s.payload = p->original;
    ssf_patch((spt_store - spt_image) * 4, posted ? *spt_store : 0);
    changed_packet = posted;
    const unsigned control = r->gate << SSA_GATE_SHIFT | r->issue << SSL_PHASE_SHIFT | SPT_LOOP |
                             (r->reader == SSL_MI ? SSA_MI : 0) | (posted ? SSL_POSTED : 0) |
                             (r->mode == SSL_PAIR ? SSL_PILOT : 0);
    ((spt_worker *)ACCU_SCRATCH(ssf_code))(&r->s, control);
    r->flags = ssl_check(r, p);
    ssl_retire(r, p);
}

static SSL_TEXT void ssl_patch(const uint32_t *from, const uint32_t *to)
{
    const unsigned pc = (from - spt_image) * 4;
    ssf_patch(pc, ssf_branch(pc, (to - spt_image) * 4));
    ssf_patch(pc + 4, 0);
}

static SSL_TEXT void ssl_run(struct accu_result *result, unsigned profile,
                             uint32_t origin, uint32_t original, uint32_t status)
{
    /* Keep the ordinary SW after the neutral packet's terminator.
       SI ownership already checked that the PIF control byte is zero. */
    if (original >> 24 != 0xfe) {
        accu_skip(result, 0x200u | original >> 24);
        return;
    }
    volatile struct ssl_packet *const p = UncachedAddr(ACCU_SCRATCH(probe_packet));
    data_cache_hit_writeback_invalidate(CachedAddr((const void *)p), sizeof *p);
    memset((void *)p, 0, offsetof(struct ssl_packet, rows));
    p->magic = SSL_MAGIC;
    p->version = 1;
    p->profile = profile;
    p->stride = sizeof p->rows[0];
    p->expected = SSL_ROWS;
    p->origin = origin;
    p->worker = SSF_CODE;
    p->store = SSF_CODE + (spt_store - spt_image) * 4;
    p->cached = SSF_CODE + SSL_CACHED_OFFSET;
    p->imem = SPT_IMEM;
    p->original = original;
    p->guard = uncached_scratch()->saved[1];
    p->status = status;
    p->vi[0] = refresh_read(0xa4400000);
    p->vi[1] = refresh_read(0xa4400024);
    accu_after_cleanup(ssl_capture);
    const uint32_t sp = refresh_read(0xa4040010), pc = refresh_read(0xa4080000), irq = *mi_irq & 1u;
    if (!(sp & 1))
        p->flags |= SFE_BAD_SP;
    if (accu_refresh_devices_busy() || p->vi[0] || p->vi[1])
        p->flags |= SFE_BAD_SETUP;
    if (4 * (ssl_end - spt_image) > SSL_CACHED_OFFSET || ssa_body_end - ssa_body != SSA_BODY_WORDS)
        p->flags |= SFE_BAD_BODY;
    if (p->flags) {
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
    accu_install_code((void *)(uintptr_t)p->cached, ssa_body, SSA_BODY_WORDS * 4);
    accu_install_code(ACCU_SCRATCH(ssf_code), spt_image, 4 * (ssl_end - spt_image));
    ssl_patch(spt_offer_gate, ssl_offer);
    ssl_patch(spt_store_publish, ssl_after_store);
    ssl_patch(ssa_trace, ssl_after_read);

    for (unsigned i = 0; i < SSL_ROWS && !changed_packet; ++i) {
        ssl_visit(p, profile == SSL_REVERSE ? SSL_ROWS - 1 - i : i);
        if (refresh_read(0xa4040010) != sp || refresh_read(0xa4080000) != pc ||
            (*mi_irq & 1u) != irq || accu_refresh_devices_busy())
            p->rows[p->count - 1].flags |= SFE_BAD_SP;
        p->flags |= p->rows[p->count - 1].flags;
    }
    const uint32_t volatile *const cached = UncachedAddr((const void *)(uintptr_t)p->cached);
    for (unsigned i = 0; i < SSA_BODY_WORDS; ++i)
        if (cached[i] != ssa_body[i] || imem[i] != ssa_body[i])
            p->flags |= SFE_BAD_BODY;
    sfe_restore_sp();
    if (p->count != SSL_ROWS)
        p->flags |= SFE_BAD_SETUP;
    accu_exact_scored(result, p->flags, SSL_BAD_STATE | SSL_BAD_CLOCKS);
}

#undef SSL_TEXT
#undef SSL_DATA
