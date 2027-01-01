/* Use the RGC1 guarded CPU opening and the PSR1 single local tap
 * method. A resident scalar worker offers an incumbent descriptor
 * and its follower. The CPU issues one load to the follower word
 * without an earlier CPU post to SP. The SGI RSP guide §§4.2–4.4
 * defines the DMA staging registers, FULL and BUSY. */
#include "cbus_late_contender_layout.h"

enum {
    LCC_ID = 4126, LCC_MAGIC = 0x4c434331, /* LCC1 */
    LCC_CPU = 1, LCC_OWNER = 2, LCC_NEXT = 4,
    LCC_OLD = 0x31495c37, LCC_OWNER_TAG = 0xdac13500, LCC_NEXT_TAG = 0x4e9a0010,
    LCC_FIRST = 114, LCC_LAST = 188, LCC_CAPACITY = 160, LCC_ROWS = 1980, LCC_SPACE = 256,
    LCC_READBACK = 512, LCC_LOAD_CLOCKS = 1024, LCC_LOCAL = 2048,
};
enum lcc_profile {
    LCC_SHORT = 1, LCC_LONG, LCC_SCOUT_TAPS, LCC_HELD,
    LCC_SHORT_TAPS, LCC_LONG_TAPS, LCC_HELD_TAPS, LCC_LONG_REPLY, LCC_LATE_OFFER, LCC_SOLO_TAPS,
};
enum lcc_probe { LCC_NO_TAP, LCC_TAIL, LCC_HEAD, LCC_FULL, LCC_BUSY };
enum lcc_op { LCC_RD, LCC_MEM_ADDR, LCC_DRAM_ADDR, LCC_FOLLOW, LCC_OWNER_LOAD,
              LCC_FOLLOW_LOAD, LCC_READ_FULL, LCC_READ_BUSY };

struct lcc_route {
    uint8_t arms, phase, opening, owner_bytes, next_bytes, next_slot, tap, slot;
};

struct lcc_row {
    struct lcc_route route;
    struct rcs_clock clock;
    uint32_t flags, observed, ri_after, status, before[2], after[2];
};

struct lcc_packet {
    uint32_t magic, version, stride, id, profile, count, expected, flags, origin, elapsed;
    uint32_t load_pc, release_pc, entry_pc, owner_pc, source, next_source;
    struct lcc_row rows[LCC_ROWS];
    uint32_t saved_mi_mask;
};
#define LCC_PACKET (*(struct lcc_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct lcc_row) == 120 && offsetof(struct lcc_packet, rows) == 64 &&
               sizeof LCC_PACKET + 64 <= ACCU_probe_packet_BYTES &&
               LCC_OWNER_SLOT < LCC_STAGE_SLOT && LCC_STAGE_SLOT + 1 < LCC_NEXT_SLOT &&
               LCC_RSP_OWNER + LCC_CAPACITY + 4 < LCC_RSP_NEXT &&
               (SP_ADDRESS >> 11) == (LCC_SOURCE >> 11) &&
               SP_ADDRESS + LCC_CAPACITY + 4 < LCC_SOURCE,
               "LCC1 independent words, resident slots and capture capacity");

extern const uint32_t lcc_rsp[], lcc_rsp_break[], lcc_rsp_end[], lcc_ops[];

static void lcc_restore(void)
{
    const uint32_t saved = LCC_PACKET.saved_mi_mask;
    accu_probe_restore_sp_video();
    uint32_t restore = 0;
    for (unsigned i = 0; i < 6; ++i)
        restore |= (saved & (1u << i) ? 2u : 1u) << (2 * i);
    *mask = restore;
    dma_barrier();
}

static void lcc_seed(void)
{
    uint32_t *const owner_cached = cached(SP_ADDRESS - 16);
    uint32_t *const next_cached = cached(LCC_SOURCE - 16);
    data_cache_hit_writeback_invalidate(owner_cached, LCC_CAPACITY + 32);
    data_cache_hit_writeback_invalidate(next_cached, LCC_CAPACITY + 32);
    volatile uint32_t *const owner = UncachedAddr(owner_cached + 4);
    volatile uint32_t *const next = UncachedAddr(next_cached + 4);
    owner[-1] = owner[LCC_CAPACITY / 4] = GUARD;
    next[-1] = next[LCC_CAPACITY / 4] = ~GUARD;
    for (unsigned i = 0; i < LCC_CAPACITY / 4; ++i) {
        owner[i] = LCC_OWNER_TAG + i;
        next[i] = LCC_NEXT_TAG + i;
    }
    dma_barrier();
}

static bool lcc_stage(const struct lcc_route *r, unsigned *last_next, unsigned *last_tap)
{
    if (accu_refresh_devices_busy() || vi[0] || vi[9] || (*mi_interrupt & (1 | MI_DP)))
        return false;
    *sp_status = SP_STAGE;
    *pc = RCS_IMEM;
    if (*last_next)
        imem[*last_next] = 0;
    if (*last_tap)
        imem[*last_tap] = 0;
    *last_next = r->next_slot;
    *last_tap = r->slot;
    imem[LCC_OWNER_SLOT] = r->arms & LCC_OWNER ? lcc_ops[LCC_RD] : 0;
    imem[LCC_STAGE_SLOT] = r->arms & LCC_NEXT ? lcc_ops[LCC_MEM_ADDR] : 0;
    imem[LCC_STAGE_SLOT + 1] = r->arms & LCC_NEXT ? lcc_ops[LCC_DRAM_ADDR] : 0;
    imem[r->next_slot] = r->arms & LCC_NEXT ? lcc_ops[LCC_FOLLOW] : 0;
    if (r->tap)
        imem[r->slot] = lcc_ops[LCC_OWNER_LOAD + r->tap - 1] |
                       (r->tap == LCC_TAIL ? r->owner_bytes - 4 : 0);

    volatile uint32_t *const owner = dmem + LCC_RSP_OWNER / 4;
    volatile uint32_t *const next = dmem + LCC_RSP_NEXT / 4;
    owner[-1] = owner[LCC_CAPACITY / 4] = ~GUARD;
    next[-1] = next[LCC_CAPACITY / 4] = GUARD;
    for (unsigned i = 0; i < LCC_CAPACITY / 4; ++i) {
        owner[i] = LCC_OLD;
        next[i] = LCC_OLD;
    }
    dmem[LCC_RSP_OWNER_LEN / 4] = r->owner_bytes - 1;
    dmem[LCC_RSP_NEXT_LEN / 4] = r->next_bytes - 1;
    dmem[LCC_RSP_RESULT / 4] = GUARD;
    regs[0] = LCC_RSP_OWNER;
    regs[1] = SP_ADDRESS;
    dma_barrier();
    return (*sp_status & 0x7f) == (SP_STATUS_HALTED | 0x40) && *pc == RCS_IMEM;
}

static unsigned lcc_grade_load(const struct lcc_route *r, unsigned clocks, uint32_t value)
{
    if (r->tap || !(r->arms & LCC_CPU) || (r->owner_bytes != 128 && r->owner_bytes != 144) ||
        r->next_bytes != 8 || r->next_slot != LCC_NEXT_SLOT)
        return 0;
    /* Count measures the return. The tag identifies the sampled word
       independently of how long the reply took. */
    const unsigned phase = r->phase % 3;
    const unsigned quiet = 33 + ((phase + r->opening) % 3 == 1);
    const bool owner = r->arms & LCC_OWNER, follow = r->arms & LCC_NEXT;
    const bool long_owner = r->owner_bytes == 144;
    const unsigned cutoff = 118 - (phase == 1) + (owner && long_owner ? 9 : 0);
    const bool sees_follower = follow && r->opening >= cutoff;
    const unsigned expected_value = sees_follower ? LCC_NEXT_TAG : LCC_OLD;
    unsigned expected = quiet;
    if (owner) {
        const unsigned owner_close = long_owner ? 186 - (phase == 1) : 178 + (phase == 0);
        const unsigned transition_start = long_owner ? 151 : 141;
        const unsigned first_quiet = long_owner ? 171 : 153;
        if (!sees_follower && r->opening + quiet < owner_close)
            expected = owner_close - r->opening;
        if (sees_follower && r->opening <= transition_start)
            expected = (long_owner ? 204 : 186) - (phase == 1) - r->opening;
        else if (sees_follower && !long_owner && r->opening == 151)
            expected += 1 + (phase == 2);
        else if (sees_follower && r->opening < first_quiet)
            expected = 0; /* The transitional return remains diagnostic. */
    } else if (sees_follower && r->opening < 141) {
        expected = 0;
    }
    return (value == expected_value ? 0 : LCC_READBACK) |
           (!expected || clocks == expected ? 0 : LCC_LOAD_CLOCKS);
}

static unsigned lcc_grade_tap(const struct lcc_route *r, uint32_t observed)
{
    if (r->next_bytes != 8 || r->next_slot != LCC_NEXT_SLOT ||
        (r->arms & (LCC_OWNER | LCC_NEXT)) != (LCC_OWNER | LCC_NEXT))
        return 0;
    const bool short_path = r->owner_bytes == 128 && r->opening >= 116 && r->opening <= 118;
    const bool long_path = r->owner_bytes == 144 && (r->opening == 114 || r->opening == 151 || r->opening == 188);
    if (!short_path && !long_path)
        return 0;

    const bool early = (r->arms & LCC_CPU) &&
                       (short_path ? r->opening < 118 - (r->phase % 3 == 1) : r->opening == 114);
    const unsigned tail = short_path ? 97 : 102;
    const unsigned head = short_path ? (early ? 116 : 101) : (early ? 122 : 114);
    const unsigned full = short_path ? (early ? 99 : 77) : (early ? 106 : 82);
    uint32_t expected;
    switch (r->tap) {
    case LCC_TAIL:
        expected = r->slot < tail ? LCC_OLD : LCC_OWNER_TAG + r->owner_bytes / 4 - 1;
        break;
    case LCC_HEAD:
        expected = r->slot < head ? LCC_OLD : LCC_NEXT_TAG;
        break;
    case LCC_FULL:
        expected = r->slot < full;
        break;
    case LCC_BUSY:
        if (!long_path)
            return 0;
        expected = r->slot < head;
        break;
    default:
        return 0;
    }
    return observed == expected ? 0 : LCC_LOCAL;
}

static unsigned lcc_guard(const struct lcc_row *r, unsigned origin)
{
    const struct lcc_route *t = &r->route;
    const struct rcs_clock *s = &r->clock;
    const bool owner = t->arms & LCC_OWNER, follow = t->arms & LCC_NEXT;
    const unsigned released_half = s->release[1] - s->release[0] - 1;
    const unsigned opening = 2 * (s->access[2] - s->release[2]) +
                             (s->access[1] - s->access[0]) - (s->release[1] - s->release[0]);
    uint32_t cycles = 0;
    unsigned bad = 0;
    if (!accu_count_phase_cycles(s->access, &cycles) || released_half > 1 ||
        s->release[2] - s->release[0] != 4 ||
        accu_count_phase_elapsed(s->release[2], origin, released_half) != t->phase ||
        opening != t->opening || s->released - s->release[2] > 64 ||
        s->irq[1] - s->irq[0] > 32 || s->irq[1] - s->release[2] > 512)
        bad |= CLOCK;
    if ((s->ri[0] ^ s->ri[1]) != RI_BANK || !(s->ri[1] & RI_ENABLE) ||
        ((s->ri[1] ^ r->ri_after) & ~RI_BANK) || s->edge[1] - s->edge[0] > 128 ||
        s->prime[0] - s->edge[1] < 768 || s->prime[0] - s->edge[0] > 896 ||
        s->prime[2] != LCC_OWNER_TAG)
        bad |= ANCHOR;
    if ((r->status & 0x7f) != 0x43 || (*mi_interrupt & (1 | MI_DP)) != 1 ||
        *pc != RCS_IMEM + 4 * (lcc_rsp_break - lcc_rsp + 1) || vi[0] || vi[9])
        bad |= RETIRE;
    const unsigned mem = follow ? LCC_RSP_NEXT + t->next_bytes :
                              owner ? LCC_RSP_OWNER + t->owner_bytes : r->before[0];
    const unsigned dram = follow ? LCC_SOURCE + t->next_bytes :
                               owner ? SP_ADDRESS + t->owner_bytes : r->before[1];
    if (r->after[0] != mem || r->after[1] != dram)
        bad |= RETIRE;
    const volatile uint32_t *const src = UncachedAddr(cached(SP_ADDRESS));
    const volatile uint32_t *const next_src = UncachedAddr(cached(LCC_SOURCE));
    const volatile uint32_t *const local = dmem + LCC_RSP_OWNER / 4;
    const volatile uint32_t *const next = dmem + LCC_RSP_NEXT / 4;
    if (local[-1] != ~GUARD || local[LCC_CAPACITY / 4] != ~GUARD ||
        next[-1] != GUARD || next[LCC_CAPACITY / 4] != GUARD ||
        src[-1] != GUARD || src[LCC_CAPACITY / 4] != GUARD ||
        next_src[-1] != ~GUARD || next_src[LCC_CAPACITY / 4] != ~GUARD)
        bad |= PAYLOAD;
    for (unsigned i = 0; i < LCC_CAPACITY / 4; ++i)
        if (src[i] != LCC_OWNER_TAG + i || next_src[i] != LCC_NEXT_TAG + i ||
            local[i] != (owner && i < t->owner_bytes / 4 ? LCC_OWNER_TAG + i : LCC_OLD) ||
            next[i] != (follow && i < t->next_bytes / 4 ? LCC_NEXT_TAG + i : LCC_OLD))
            bad |= PAYLOAD;
    const unsigned observed = r->observed;
    if (t->tap == LCC_NO_TAP && observed != LCC_UNTAPPED)
        bad |= TAP;
    if (t->tap == LCC_TAIL && observed != LCC_OLD &&
        (!owner || observed != LCC_OWNER_TAG + t->owner_bytes / 4 - 1))
        bad |= TAP;
    if (t->tap == LCC_HEAD && observed != LCC_OLD && (!follow || observed != LCC_NEXT_TAG))
        bad |= TAP;
    if (t->tap >= LCC_FULL && observed > 1)
        bad |= TAP;
    if (t->arms & LCC_CPU) {
        if (s->value != LCC_OLD && (!follow || s->value != LCC_NEXT_TAG))
            bad |= TAP;
    } else if (s->value || cycles != 5) {
        bad |= TAP;
    }
    return bad | lcc_grade_load(t, cycles, s->value) | lcc_grade_tap(t, observed);
}

static bool lcc_take(struct lcc_packet *p, struct lcc_route route, unsigned *last_next, unsigned *last_tap)
{
    if (p->count == LCC_ROWS) {
        p->flags |= LCC_SPACE;
        return false;
    }
    struct lcc_row *const r = &p->rows[p->count++];
    *r = (struct lcc_row){.route = route};
    if (!lcc_stage(&route, last_next, last_tap)) {
        p->flags |= r->flags = SETUP;
        return false;
    }
    r->before[0] = regs[0];
    r->before[1] = regs[1];
    LIVE.origin = p->origin;
    LIVE.advance = 211 - route.opening;
    const uintptr_t target = route.arms & LCC_CPU ? (uintptr_t)(dmem + LCC_RSP_NEXT / 4) : 0;
    if (((rcs_runner *)RCS_CPU)(&LIVE, (uintptr_t)UncachedAddr(cached(SP_ADDRESS)), target, route.phase)) {
        p->flags |= r->flags = CLOCK;
        return false;
    }
    r->clock = LIVE.clock;
    r->ri_after = *ri;
    r->status = *sp_status;
    r->after[0] = regs[0];
    r->after[1] = regs[1];
    r->observed = dmem[LCC_RSP_RESULT / 4];
    r->flags = lcc_guard(r, p->origin);
    p->flags |= r->flags;
    *sp_status = SP_STAGE;
    return !(r->flags & RETIRE);
}

static unsigned lcc_order(unsigned i, unsigned n, bool reverse)
{
    return reverse ? n - 1 - i : i;
}

static void lcc_focus(struct lcc_packet *p, unsigned owner, bool reverse, bool solo)
{
    static const uint8_t openings[][3] = {
        {116, 117, 118}, /* 128-byte incumbent or no incumbent. */
        {116, 122, 128}, /* Held-out geometry. */
        {125, 126, 127}, /* 144-byte incumbent. */
    };
    const uint8_t *const ages = openings[(owner - 128) / 8];
    const unsigned age_count = sizeof openings[0];
    static const uint8_t tail[] = {85, 89, 93, 97, 98, 99, 100, 101, 102, 103, 104, 105, 106, 107, 109, 112};
    static const uint8_t head[] = {87, 91, 95, 99, 101, 103, 105, 107, 109, 110, 111, 112, 113, 114, 115,
                                   116, 117, 118, 119, 120, 122, 128};
    static const uint8_t full[] = {75, 77, 79, 83, 87, 91, 95, 97, 98, 99, 100, 101, 102, 104, 108, 113};
    static const struct {
        const uint8_t *slots;
        unsigned count, client;
    } cuts[] = {
        {tail, sizeof tail, LCC_OWNER}, {head, sizeof head, LCC_NEXT}, {full, sizeof full, LCC_OWNER},
    };
    const unsigned probes = solo ? 2 : 3;
    _Static_assert(6 * sizeof openings[0] * 2 * (sizeof tail + sizeof head + sizeof full) <= LCC_ROWS,
                   "LCC1 focused taps fit in one mailbox");
    p->expected = 6 * age_count * 2 * (sizeof tail + sizeof head + (solo ? 0 : sizeof full));
    unsigned last_next = 0, last_tap = 0;
    for (unsigned ph = 0; ph < 6; ++ph) {
        const unsigned phase = lcc_order(ph, 6, reverse);
        for (unsigned i = 0; i < age_count; ++i) {
            const unsigned opening = ages[lcc_order(i, age_count, reverse)];
            for (unsigned a = 0; a < 2; ++a) {
                for (unsigned t = 0; t < probes; ++t) {
                    const unsigned probe = lcc_order(t, probes, reverse);
                    const unsigned arms = (solo ? cuts[probe].client : LCC_OWNER | LCC_NEXT) |
                                          lcc_order(a, 2, reverse);
                    for (unsigned k = 0; k < cuts[probe].count; ++k) {
                        const unsigned slot = cuts[probe].slots[lcc_order(k, cuts[probe].count, reverse)];
                        if (!lcc_take(p, (struct lcc_route){arms, phase, opening, owner, 8,
                                      LCC_NEXT_SLOT, LCC_TAIL + probe, slot}, &last_next, &last_tap))
                            return;
                    }
                }
            }
        }
    }
}

static bool lcc_loads(struct lcc_packet *p, struct lcc_route route, const uint8_t *openings,
                      unsigned count, bool reverse)
{
    unsigned last_next = 0, last_tap = 0;
    for (unsigned ph = 0; ph < 6; ++ph) {
        route.phase = lcc_order(ph, 6, reverse);
        for (unsigned i = 0; i < count; ++i) {
            const unsigned k = lcc_order(i, count, reverse);
            route.opening = openings ? openings[k] : LCC_FIRST + k;
            for (unsigned a = 0; a < 4; ++a) {
                route.arms = (lcc_order(a, 4, reverse) << 1) | LCC_CPU;
                if (!lcc_take(p, route, &last_next, &last_tap))
                    return false;
            }
        }
    }
    return true;
}

static void lcc_compact(struct lcc_packet *p)
{
    static const uint8_t short_cuts[] = {116, 117, 118, 151, 188};
    static const uint8_t long_cuts[] = {118, 125, 126, 127, 188};
    static const uint8_t witness[][2] = {{LCC_FULL, 75}, {LCC_FULL, 95}, {LCC_HEAD, 110}};
    const unsigned probes = sizeof witness / sizeof witness[0];
    struct lcc_route route = {.owner_bytes = 128, .next_bytes = 8, .next_slot = LCC_NEXT_SLOT};
    p->expected = 6 * (4 * (sizeof short_cuts + sizeof long_cuts) + 2 * 2 * probes);
    if (!lcc_loads(p, route, short_cuts, sizeof short_cuts, false))
        return;
    route.owner_bytes = 144;
    if (!lcc_loads(p, route, long_cuts, sizeof long_cuts, false))
        return;

    unsigned last_next = 0, last_tap = 0;
    route.owner_bytes = 128;
    for (unsigned phase = 0; phase < 6; ++phase) {
        route.phase = phase;
        for (unsigned age = 116; age <= 118; age += 2) {
            route.opening = age;
            for (unsigned a = 0; a < 2; ++a) {
                route.arms = LCC_OWNER | LCC_NEXT | a;
                for (unsigned i = 0; i < probes; ++i) {
                    route.tap = witness[i][0];
                    route.slot = witness[i][1];
                    if (!lcc_take(p, route, &last_next, &last_tap))
                        return;
                }
            }
        }
    }
}

static void lcc_sweep(struct lcc_packet *p)
{
    if (!p->profile) {
        lcc_compact(p);
        return;
    }

    const bool reverse = !(p->profile & 1);
    const unsigned profile = (p->profile + 1) / 2;
    const bool taps = profile == LCC_SCOUT_TAPS;
    const unsigned owner = profile == LCC_LONG || profile == LCC_LONG_TAPS || taps ? 144 :
                           profile == LCC_HELD || profile == LCC_HELD_TAPS ? 136 : 128;
    if ((profile >= LCC_SHORT_TAPS && profile <= LCC_HELD_TAPS) || profile == LCC_SOLO_TAPS) {
        lcc_focus(p, owner, reverse, profile == LCC_SOLO_TAPS);
        return;
    }
    const unsigned next_bytes = profile == LCC_LONG_REPLY ? 128 : 8;
    const unsigned next_slot = profile == LCC_LATE_OFFER ? LCC_LATE_SLOT : LCC_NEXT_SLOT;
    if (!taps) {
        const unsigned count = LCC_LAST - LCC_FIRST + 1;
        p->expected = 6 * 4 * count;
        lcc_loads(p, (struct lcc_route){.owner_bytes = owner, .next_bytes = next_bytes, .next_slot = next_slot},
                  NULL, count, reverse);
        return;
    }

    static const uint8_t controls[] = {114, 151, 188};
    const unsigned count = sizeof controls;
    const unsigned slots = 12;
    p->expected = 6 * count * 2 * 4 * slots;
    unsigned last_next = 0, last_tap = 0;
    for (unsigned ph = 0; ph < 6; ++ph) {
        const unsigned phase = lcc_order(ph, 6, reverse);
        for (unsigned i = 0; i < count; ++i) {
            const unsigned k = lcc_order(i, count, reverse);
            const unsigned opening = controls[k];
            for (unsigned a = 0; a < 2; ++a) {
                const unsigned arms = LCC_OWNER | LCC_NEXT | lcc_order(a, 2, reverse);
                for (unsigned t = 0; t < 4; ++t) {
                    const unsigned tap = 1 + lcc_order(t, 4, reverse);
                    for (unsigned k2 = 0; k2 < slots; ++k2) {
                        const unsigned slot = 78 + 4 * lcc_order(k2, slots, reverse);
                        if (!lcc_take(p, (struct lcc_route){arms, phase, opening, owner, 8,
                                      LCC_NEXT_SLOT, tap, slot}, &last_next, &last_tap))
                            return;
                    }
                }
            }
        }
    }
}

static void lcc_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    struct lcc_packet *const p = &LCC_PACKET;
    memset(p, 0, offsetof(struct lcc_packet, rows));
    p->magic = LCC_MAGIC;
    p->version = 1;
    p->stride = sizeof p->rows[0];
    p->id = LCC_ID;
    p->profile = accu_test_argument();
    p->elapsed = TICKS_READ();
    p->load_pc = RCS_CPU + 4 * (rcs_cpu_load - rcs_cpu);
    p->release_pc = RCS_CPU + 4 * (rcs_cpu_release - rcs_cpu);
    p->entry_pc = RCS_IMEM;
    p->owner_pc = RCS_IMEM + 4 * LCC_OWNER_SLOT;
    p->source = SP_ADDRESS;
    p->next_source = LCC_SOURCE;
    const unsigned bytes = 4 * (rcs_cpu_end - rcs_cpu);
    p->saved_mi_mask = *mask;
    if (p->profile > 2 * LCC_SOLO_TAPS || bytes > ACCU_rcs_cpu_BYTES ||
        !accu_guard_rcp_origin(&p->origin) || !accu_probe_claim_sp_video(result)) {
        p->flags = SETUP;
    } else {
        accu_on_cleanup(lcc_restore);
        if (!accu_probe_quiet_ntsc_video() || accu_refresh_devices_busy()) {
            p->flags = SETUP;
        } else {
            *mask = 0x5556u; /* Trigger Cause only for SP BREAK. */
            accu_install_code((void *)RCS_CPU, rcs_cpu, bytes);
            for (unsigned i = 0; i < (unsigned)(lcc_rsp_end - lcc_rsp); ++i)
                imem[i] = lcc_rsp[i];
            lcc_seed();
            lcc_sweep(p);
        }
    }
    p->elapsed = TICKS_READ() - p->elapsed;
    if (!p->count || p->count != p->expected)
        p->flags |= SETUP;
    accu_exact(result, p->flags, 0);
    accu_probe_capture(LCC_ID, p, offsetof(struct lcc_packet, rows) + p->count * sizeof p->rows[0]);
}

static const struct accu_parameter_range lcc_ranges[] = {
    {1, 2, 1, "128-byte incumbent CPU openings, forward/reverse"},
    {3, 4, 1, "144-byte incumbent CPU openings, forward/reverse"},
    {5, 6, 1, "Independent RSP observation slots, forward/reverse"},
    {7, 8, 1, "136-byte held-out incumbent CPU openings, forward/reverse"},
    {9, 10, 1, "128-byte incumbent boundary observations, forward/reverse"},
    {11, 12, 1, "144-byte incumbent boundary observations, forward/reverse"},
    {13, 14, 1, "136-byte incumbent boundary observations, forward/reverse"},
    {15, 16, 1, "128-byte follower payload occupancy, forward/reverse"},
    {17, 18, 1, "Later follower offer with the same incumbent, forward/reverse"},
    {19, 20, 1, "Isolated RSP publication controls, forward/reverse"},
};
static const struct accu_parameters lcc_parameters = {
    .ranges = lcc_ranges, .range_count = sizeof lcc_ranges / sizeof *lcc_ranges,
};
const struct accu_test_meta accu_meta_4126 = {.parameters = &lcc_parameters};
