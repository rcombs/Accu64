#include "icache_vi_enable_layout.h"
#include "cpu/count_phase.h"

enum {
    VFE_MAGIC = 0x56464531, /* VFE1 */
    VFE_CONTROL = 0x311e, VFE_OFF_DWELL = 4352,
    VFE_BANK_BASE = 128, VFE_BANK_LATE = 768,
    VFE_STEP = 4, VFE_LAST = 148,
    VFE_FINE = 10, VFE_AGES = VFE_LAST / VFE_STEP + 2 + VFE_FINE,
    VFE_SETUP_CELLS = 2 * 2 * 2, VFE_CELLS = VFE_SETUP_CELLS * VFE_AGES * 2,
    VFE_ROWS = VISITS * VFE_CELLS,
};
#define VFE_PRIME_VALUE UINT32_C(0x69d420eb)

struct vfe_trace {
    uint32_t origin, cold, bank_age;
    uint32_t tag_before, tag_after, ri_lo, ri_hi, ri_word, h_stamp;
    uint32_t before[3], open[3], close[3], prime, value, complete;
};

struct vfe_row {
    uint32_t visit, fresh, late_bank, enable, pad, flags;
    uint32_t beam_before, beam_after, ri_after, control, h_total;
    uint32_t issue_phase, demand_age, cycles;
    struct vfe_trace trace;
};

struct vfe_point { uint32_t lo, current, ri, hi; };
struct vfe_witness {
    uint32_t visit, fresh, late_bank, enable, flags;
    struct vfe_trace trace;
    struct vfe_point first, before[2], after[2], last;
};

struct vfe_packet {
    uint32_t magic, version, profile, count, flags, stride, origin, elapsed;
    uint32_t code, h_store, store, demand, prime, scan, witness_count, witness_stride;
    struct accu_result grade;
    struct devices start, end;
    struct vfe_witness witness[VISITS * VFE_SETUP_CELLS];
    struct vfe_row rows[VFE_ROWS];
};

#define VFE_WORK (*(struct vfe_trace *)(ACCU_SCRATCH(probe_packet) + ACCU_probe_packet_BYTES - VFE_WORK_BYTES))

_Static_assert(sizeof(struct vfe_trace) == VFE_TRACE_BYTES && offsetof(struct vfe_trace, before) == VFE_BEFORE &&
               offsetof(struct vfe_trace, tag_after) == VFE_TAG_AFTER &&
               offsetof(struct vfe_trace, complete) == VFE_COMPLETE &&
               sizeof(struct vfe_row) == 140 && sizeof(struct vfe_witness) == 200 &&
               offsetof(struct vfe_packet, rows) == 3440 &&
               sizeof(struct vfe_packet) + VFE_WORK_BYTES + 64 <= ACCU_probe_packet_BYTES,
               "VI enable trace and reserved live work");
_Static_assert(VFE_CODE == ACCU_SCRATCH_BASE + ACCU_rdp_vi_transition_code_OFFSET &&
               VFE_CODE_BYTES <= VFE_PRIME_OFF &&
               VFE_PRIME_OFF + 4 <= ACCU_rdp_vi_transition_code_BYTES &&
               VFE_PRIME_OFF < 0x800 && VFE_COLD_OFF % 32 == 0,
               "Warmed runner and same-page RDRAM prime");

extern const uint32_t vfe_image[], vfe_end[], vfe_h_store[], vfe_store[], vfe_demand[];

static inline uint32_t vfe_pc(const uint32_t *at)
{
    return VFE_CODE + (uintptr_t)at - (uintptr_t)vfe_image;
}

static void vfe_select_h(bool fresh)
{
    const uint32_t instruction = fresh ? *vfe_h_store : 0;
    accu_install_code((void *)vfe_pc(vfe_h_store), &instruction, sizeof instruction);
}

static uint32_t vfe_prepare(bool fresh)
{
    /* Both arms start after a long stopped hold. The fresh arm changes
       H_TOTAL in the fixed SW slot just before enabling or staying off. */
    vi[0] = 0;
    vi[7] = fresh ? 2047 : VFE_H_TOTAL;
    __asm__ volatile("sync" ::: "memory");
    const uint32_t start = TICKS_READ();
    while (TICKS_READ() - start < VFE_OFF_DWELL) {}
    return vi[4];
}

static void vfe_run(struct vfe_trace *trace, unsigned origin, unsigned visit, bool late_bank,
                    bool enable, bool cold, unsigned pad)
{
    VFE_WORK = (struct vfe_trace){.origin = origin, .cold = cold,
                                 .bank_age = late_bank ? VFE_BANK_LATE : VFE_BANK_BASE};
    typedef void (*runner)(struct vfe_trace *, unsigned, unsigned, unsigned);
    ((runner)VFE_CODE)(&VFE_WORK, pad, enable ? VFE_CONTROL : 0, visit ? 3 : 0);
    *trace = VFE_WORK;
}

static bool vfe_half(const uint32_t stamp[3], unsigned *half)
{
    const unsigned delta = stamp[1] - stamp[0];
    if ((delta != 1 && delta != 2) || stamp[2] - stamp[0] != 4)
        return false;
    *half = delta - 1;
    return true;
}

static unsigned vfe_check(const struct vfe_trace *t, bool cold, unsigned pad,
                          uint32_t refresh, uint32_t *phase, uint32_t *age, uint32_t *cycles)
{
    const uint32_t elapsed = t->before[2] - t->ri_hi;
    if (!t->complete || t->ri_hi - t->ri_lo > 128 ||
        elapsed < t->bank_age || elapsed > t->bank_age + 128)
        return BAD_PHASE;
    unsigned flags = 0;
    if ((t->ri_word & (ICL_RI_ENABLE | ICL_RI_BANK)) != (ICL_RI_ENABLE | ICL_RI_BANK) ||
        ((t->ri_word ^ refresh) & ~ICL_RI_BANK))
        flags |= BAD_DEVICE;
    const uint32_t valid_tag = (((VFE_CODE + VFE_COLD_OFF) & 0x00fff000u) >> 4) | 0x80;
    if ((t->tag_after & 0xffffff80u) != valid_tag || (cold ? (t->tag_before & 0x80) != 0 :
        (t->tag_before & 0xffffff80u) != valid_tag))
        flags |= BAD_CODE;
    if (t->prime != VFE_PRIME_VALUE || t->value != VFE_SIGNATURE)
        flags |= BAD_RETURN;

    unsigned before_half;
    uint32_t elapsed_cycles;
    const unsigned open_delta = t->open[1] - t->open[0];
    const uint32_t stamps[] = {t->before[0], t->before[1], t->before[2],
                               t->close[0], t->close[1], t->close[2]};
    if (!vfe_half(t->before, &before_half) || (open_delta != 1 && open_delta != 2) ||
        t->close[0] - t->open[2] != 1 || !accu_count_phase_cycles(stamps, &elapsed_cycles))
        return flags | BAD_PHASE;
    *phase = (2 * ((t->before[2] - t->origin) % 3) + before_half + 1) % 6;
    /* The two upstream stamps recover the approach before lookahead
       blocks the last stamp in the warm line. Its scheduled slot is
       eight cycles after open[0]. The CONTROL SW and sequential
       target both follow their respective reference slots by one. */
    *age = 2u * (t->open[0] - t->before[2]) + open_delta - 1 - before_half + 8;
    if (*age != pad + 12 || elapsed_cycles < *age + 2)
        return flags | BAD_PHASE;
    *cycles = elapsed_cycles - *age;
    return flags;
}

static unsigned vfe_pad(unsigned slot)
{
    /* Retain the four-clock sweep and add cuts at admission, +66, and
       the return to the uncontended service time. */
    static const uint8_t fine[VFE_FINE] = {21, 22, 23, 54, 101, 102, 103, 105, 106, 107};
    if (slot < VFE_FINE)
        return fine[slot];
    slot -= VFE_FINE;
    return slot * VFE_STEP <= VFE_LAST ? slot * VFE_STEP : VFE_MAX_PAD;
}

static struct vfe_point vfe_point(void)
{
    volatile const uint32_t *const ri = (void *)0xa4700010u;
    struct vfe_point p;
    p.lo = TICKS_READ();
    p.current = vi[4];
    p.ri = *ri;
    p.hi = TICKS_READ();
    return p;
}

static void vfe_observe(struct vfe_witness *w, uint32_t origin, unsigned visit,
                        unsigned fresh, unsigned late_bank, unsigned enable)
{
    *w = (struct vfe_witness){.visit = visit, .fresh = fresh, .late_bank = late_bank, .enable = enable};
    const uint32_t stopped = vfe_prepare(fresh);
    vfe_run(&w->trace, origin, visit, late_bank, enable, false, 0);
    w->first = vfe_point();
    unsigned count = 0;
    struct vfe_point prior = w->first;
    do {
        w->last = vfe_point();
        if ((prior.current ^ w->last.current) & 0x3fe) {
            w->before[count] = prior;
            w->after[count++] = w->last;
            if (count == 2)
                break;
        }
        prior = w->last;
    } while (prior.hi - w->first.lo < 7000);

    uint32_t phase, age, cycles;
    w->flags = vfe_check(&w->trace, false, 0, w->last.ri, &phase, &age, &cycles);
    if ((stopped & 0x3fe) > 2 || vi[7] != VFE_H_TOTAL || vi[0] != (enable ? VFE_CONTROL : 0) ||
        (enable ? count != 2 || (w->after[0].current & 0x3fe) != 2 ||
                             (w->after[1].current & 0x3fe) != 4 : count != 0))
        w->flags |= BAD_DEVICE;
}

static bool vfe_state(struct devices state, uint32_t scan)
{
    if (state.vi != 0 && state.vi != VFE_CONTROL)
        return false;
    state.vi = 0; /* Reuse the quiet-client guard with H closed. */
    return device_window_ok(&state, false, scan, WINDOW_V) && (state.refresh & ICL_RI_ENABLE) &&
           vi[6] == 525 && vi[8] == 0x0c150c15;
}

static void vfe_grade(struct accu_result *result, const struct vfe_packet *p)
{
    accu_exact(result, p->flags, 0);
    if (p->flags)
        return;
    for (unsigned i = 0; i < p->count; ++i) {
        const struct vfe_row *const row = &p->rows[i];
        if (!row->trace.cold) {
            accu_timing_in_range(row->cycles, 2, 2);
        } else if (!row->enable || row->demand_age <= 28 || row->demand_age >= 124) {
            /* Sequential line replacement preserves the same-page
               45/46-clock envelope across the anchored CPU phases. */
            accu_timing_in_range(row->cycles, 45, 46);
        } else if (!row->fresh && row->late_bank && (row->demand_age == 36 || row->demand_age == 68)) {
            /* Both launches hit the same long-service plateau in the
               settled, later-RI arm. Grade their common finish, keeping
               the mixed admission cells as separate observations. */
            const struct vfe_trace *const t = &row->trace;
            const unsigned phase = row->visit ? 0 : 3;
            accu_timing_in_range(row->issue_phase, phase, phase);
            accu_timing_in_range(t->before[2] - t->ri_hi, 825, 838);
            accu_timing_in_range(t->before[2] - t->ri_lo, 850, 868);
            accu_timing_in_range(row->demand_age + row->cycles, 157, 166);
        }
    }
    accu_timing_finish(result);
}

void accu_icache_vi_enable(struct accu_result *result, unsigned profile)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    struct vfe_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    void *const code = ACCU_SCRATCH(rdp_vi_transition_code);
    void *const plane = ACCU_SCRATCH(timed_scanout);
    *p = (struct vfe_packet){.magic = VFE_MAGIC, .version = 2, .profile = profile,
        .stride = sizeof(struct vfe_row), .code = VFE_CODE, .h_store = vfe_pc(vfe_h_store), .store = vfe_pc(vfe_store),
        .demand = vfe_pc(vfe_demand), .prime = PhysicalAddr(code) + VFE_PRIME_OFF,
        .scan = PhysicalAddr(plane), .witness_stride = sizeof(struct vfe_witness)};

    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);
    const uint32_t start = TICKS_READ();
    if (!video(false, p->scan) || !accu_rdp_entry_phase(&p->origin) ||
        (uintptr_t)vfe_end - (uintptr_t)vfe_image != VFE_CODE_BYTES) {
        p->flags = BAD_DEVICE;
        goto done;
    }
    vi[10] = WINDOW_V;
    vi[4] = 0;
    data_cache_hit_writeback_invalidate(plane, ACCU_timed_scanout_BYTES);
    volatile uint32_t *const pixels = UncachedAddr(plane);
    for (unsigned i = 0; i < ACCU_timed_scanout_BYTES / 4; ++i)
        pixels[i] = SCAN_WORD;
    accu_install_code(code, vfe_image, VFE_CODE_BYTES);
    volatile uint32_t *const prime = UncachedAddr((uint8_t *)code + VFE_PRIME_OFF);
    data_cache_hit_writeback_invalidate((uint8_t *)code + VFE_PRIME_OFF, sizeof *prime);
    *prime = VFE_PRIME_VALUE;
    __asm__ volatile("sync" ::: "memory");
    snapshot(&p->start);
    if (!vfe_state(p->start, p->scan)) {
        p->flags = BAD_DEVICE;
        goto done;
    }

    const uint32_t status = C0_STATUS();
    C0_WRITE_STATUS(status & ~1u);
    for (unsigned pass = 0; pass < VISITS; ++pass) {
        const unsigned visit = pass ^ (profile == VFE_REVERSE);
        for (unsigned arm = 0; arm < VFE_SETUP_CELLS; ++arm) {
            const unsigned setup = visit ? VFE_SETUP_CELLS - 1 - arm : arm;
            const unsigned fresh = setup / 4, late_bank = setup / 2 % 2, enable = setup % 2;
            vfe_select_h(fresh);
            for (unsigned step = 0; step < VFE_AGES * 2; ++step) {
                const unsigned cell = visit ? VFE_AGES * 2 - 1 - step : step;
                const unsigned age = cell / 2, cold = cell % 2;
                struct vfe_row *const r = &p->rows[p->count++];
                *r = (struct vfe_row){.visit = visit, .fresh = fresh, .late_bank = late_bank, .enable = enable,
                                      .pad = vfe_pad(age)};
                r->beam_before = vfe_prepare(fresh);
                vfe_run(&r->trace, p->origin, visit, late_bank, enable, cold, r->pad);
                r->beam_after = vi[4];
                r->ri_after = *(volatile const uint32_t *)0xa4700010u;
                r->control = vi[0];
                r->h_total = vi[7];
                r->flags = vfe_check(&r->trace, cold, r->pad, r->ri_after,
                                     &r->issue_phase, &r->demand_age, &r->cycles);
                if ((r->beam_before & 0x3fe) > 2 || (r->beam_after & 0x3fe) > 2 ||
                    r->control != (enable ? VFE_CONTROL : 0) || r->h_total != VFE_H_TOTAL)
                    r->flags |= BAD_DEVICE;
                p->flags |= r->flags;
            }
            struct vfe_witness *const w = &p->witness[p->witness_count++];
            vfe_observe(w, p->origin, visit, fresh, late_bank, enable);
            p->flags |= w->flags;
        }
    }
    C0_WRITE_STATUS(status);
    snapshot(&p->end);
    if (!vfe_state(p->end, p->scan) || *prime != VFE_PRIME_VALUE)
        p->flags |= BAD_DEVICE;
    vfe_select_h(true);
    if (!code_intact(code, vfe_image, VFE_CODE_BYTES))
        p->flags |= BAD_CODE;
    for (unsigned i = 0; i < ACCU_timed_scanout_BYTES / 4; ++i)
        if (pixels[i] != SCAN_WORD) {
            p->flags |= BAD_CODE;
            break;
        }
done:
    vfe_grade(result, p);
    p->grade = *result;
    p->elapsed = TICKS_READ() - start;
    const size_t bytes = offsetof(struct vfe_packet, rows) + p->count * sizeof(struct vfe_row);
    data_cache_hit_writeback(p, bytes);
    accu_probe_capture(ACCU_ICACHE_CLOSED_LINE, p, bytes);
}
