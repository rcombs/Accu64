#define FULLSYNC_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.9.rdp_z_fullsync")))
#define FULLSYNC_DATA __attribute__((section(".rodata.accu64.after_scopes.final.9.rdp_z_fullsync")))

enum {
    SFR_MAGIC = 0x53465231, /* SFR1 */
    SFR_BARE = 0, SFR_NOP_PREFIX, SFR_LOADSYNC, SFR_PIPESYNC, SFR_NO_IRQ,
    SFR_LISTS = 5, SFR_OBSERVERS = 2, SFR_VISITS = 4,
    SFR_ARMS = SFR_LISTS * SFR_OBSERVERS, SFR_TOTAL = SFR_VISITS * SFR_ARMS,
    SFR_WORDS = 8, SFR_GUARD = 0x735ac36du, SFR_RI = 0xa4700010, SFR_BAD_ORDER = 0x20,
    SFR_REFRESH_ENABLE = 0x20000,
};
enum { SFR_CURRENT, SFR_IRQ };

static const uint32_t fullsync_prefix[SFR_LISTS] FULLSYNC_DATA = {
    [SFR_BARE] = 0xe9000000, [SFR_LOADSYNC] = 0xe6000000, [SFR_PIPESYNC] = 0xe7000000,
};

struct fullsync_devices {
    uint32_t sp_status, ai_len, ai_status, pi_status, si_status, ri;
};
struct fullsync_row {
    uint32_t visit, list, observer, flags;
    struct short_plan plan;
    struct short_state before, after;
    struct bracket ack_ticks;
    uint32_t ack, start, end, beam_before, beam_after;
    struct fullsync_devices devices_before, devices_after;
    uint32_t words[SFR_WORDS];
};
struct fullsync_report {
    uint32_t magic, stride, total, complete, flags, base, code, plan;
    uint32_t vi_control, h_start, v_start, limit, settle, visits;
    struct fullsync_row rows[SFR_TOTAL];
};

#define fullsync_packet (*(struct fullsync_report *)ACCU_SCRATCH(probe_packet))

struct fullsync_refresh {
    uint32_t edge, phase, resume;
};
#define fullsync_live (*(struct fullsync_refresh *)(ACCU_SCRATCH(rdp_short_tmem_plan) + SHORT_PLAN_BYTES))
extern const uint32_t accu_rdp_short_tmem_clock[], accu_rdp_short_refresh[], accu_rdp_short_refresh_end[];

_Static_assert(offsetof(struct fullsync_report, rows) == 56 && sizeof(struct fullsync_row) == 260 &&
               sizeof fullsync_packet <= ACCU_probe_packet_BYTES && sizeof commands >= SFR_WORDS * 4 &&
               COMMANDS % 64 == 0 && SHORT_PLAN_BYTES + sizeof fullsync_live <= ACCU_rdp_short_tmem_plan_BYTES &&
               SHORT_PLAN_BYTES == SHORT_REFRESH_EDGE &&
               SHORT_PLAN_BYTES + offsetof(struct fullsync_refresh, phase) == SHORT_REFRESH_PHASE &&
               SHORT_PLAN_BYTES + offsetof(struct fullsync_refresh, resume) == SHORT_REFRESH_RESUME,
               "FullSync sampler and source placement");

FULLSYNC_CODE static struct fullsync_devices fullsync_devices(void)
{
    return (struct fullsync_devices){
        .sp_status = *sp, .ai_len = ai[1], .ai_status = ai[3], .pi_status = *pi, .si_status = *si,
        .ri = *(const volatile uint32_t *)SFR_RI,
    };
}

FULLSYNC_CODE static bool fullsync_quiet(const struct fullsync_devices *state)
{
    return (state->sp_status & 0xd) == 1 && !state->ai_len && !(state->ai_status & 0xc0000000u) &&
           !((state->pi_status | state->si_status) & PI_BUSY) && (state->ri & 0x20000);
}

FULLSYNC_CODE static void fullsync_trial(struct fullsync_row *r)
{
    const uint32_t prime[] = {0xe7000000, 0, 0xe9000000, 0};
    if (!submit_auxiliary(prime, sizeof prime / sizeof *prime)) {
        r->flags |= BAD_SETUP;
        return;
    }
    const uint32_t words[SFR_WORDS] = {
        fullsync_prefix[r->list], 0, 0, 0,
        r->list == SFR_BARE || r->list == SFR_NO_IRQ ? 0 : 0xe9000000, 0, 0, SFR_GUARD,
    };
    memcpy(commands, words, sizeof words);
    data_cache_hit_writeback(commands, sizeof words);

    const bool irq = r->observer == SFR_IRQ, raises = r->list != SFR_NO_IRQ;
    const uint32_t base = fullsync_packet.base;
    const uint32_t end = base + (r->list == SFR_BARE ? 8 : SHORT_BYTES);
    const volatile uint32_t *const address = irq ? mi : dp + CURRENT;
    const uint32_t mask = irq ? MI_DP : UINT32_MAX;
    const uint32_t expected = irq ? MI_DP : end;
    short_live = (struct short_plan){.end = end, .kind = SHORT_EDGE};
    fullsync_live = (struct fullsync_refresh){
        .resume = (uintptr_t)ACCU_SCRATCH(rdp_short_tmem_code) +
                  (accu_rdp_short_tmem_clock - accu_rdp_short_tmem + 2) * sizeof(uint32_t),
    };

    wait_until(TICKS_READ(), 256);
    r->devices_before = fullsync_devices();
    r->beam_before = vi[4];
    r->before = short_state();
    /* Every observer assumes warm instruction fetches. In particular the
       first CURRENT visit must not fetch sampler lines while DP is starting. */
    const uintptr_t sampler = (uintptr_t)ACCU_SCRATCH(rdp_short_tmem_code);
    const size_t sampler_bytes = (accu_rdp_short_tmem_end - accu_rdp_short_tmem) * sizeof(uint32_t);
    for (size_t offset = 0; offset < sampler_bytes; offset += 32)
        __asm__ volatile("cache 0x14,0(%0)" :: "r"(sampler + offset) : "memory");
    barrier();
    dp[START] = base;
    barrier();
    ((void (*)(struct short_plan *, volatile const uint32_t *, uint32_t, uint32_t))
        ACCU_SCRATCH(rdp_short_tmem_code))(&short_live, address, mask, expected);

    const uint32_t epoch = short_live.offer.lo;
    wait_until(epoch, SHORT_SETTLE);
    r->after = short_state();
    r->plan = short_live;
    const unsigned refresh_age = epoch - fullsync_live.edge;
    const bool aligned = (fullsync_live.phase & SFR_REFRESH_ENABLE) &&
                         refresh_age >= SHORT_REFRESH_AGE && refresh_age <= SHORT_REFRESH_LATEST;
    if (aligned)
        r->devices_before.ri = fullsync_live.phase;
    uint32_t ack_open, ack_value, ack_close;
    /* Keep the call and cached report stores out of the ACK aperture. */
    __asm__ volatile(
        ".set push\n\t"
        ".set noreorder\n\t"
        "mfc0 %0, $9\n\t"
        "sw %3, 0(%4)\n\t"
        "sync\n\t"
        "lw %1, 8(%4)\n\t"
        "mfc0 %2, $9\n\t"
        ".set pop"
        : "=&r"(ack_open), "=&r"(ack_value), "=&r"(ack_close)
        : "r"(0x800u), "r"(mi_mode)
        : "memory");
    r->ack_ticks = (struct bracket){ack_open, ack_close};
    r->ack = ack_value;
    r->devices_after = fullsync_devices();
    r->beam_after = vi[4];
    r->start = dp[START];
    r->end = dp[END];
    const volatile uint32_t *const source = UncachedAddr(commands);
    for (unsigned i = 0; i < SFR_WORDS; ++i) {
        r->words[i] = source[i];
        if (r->words[i] != words[i])
            r->flags |= BAD_DATA;
    }

    const struct short_edge *const edge = &r->plan.first;
    if (!fullsync_quiet(&r->devices_before) || !fullsync_quiet(&r->devices_after) ||
        (r->before.mi | r->ack) & MI_DP || raises != !!(r->after.mi & MI_DP) ||
        (r->before.status | r->after.status) & (DPC_UNSETTLED | SHORT_TMEM_BUSY) ||
        r->before.current == end || r->after.current != end || r->start != base || r->end != end ||
        (r->after.tmem - r->before.tmem) & SHORT_MASK)
        r->flags |= BAD_DP;
    if (irq && !raises) {
        if (edge->after.lo || edge->after.hi || edge->after.value ||
            (edge->before.value & MI_DP) || edge->before.hi - epoch < SHORT_LIMIT ||
            edge->before.hi - edge->before.lo > 128)
            r->flags |= BAD_DP;
    } else if (!edge->after.hi || (edge->after.value & mask) != expected ||
               (edge->before.hi && (edge->before.value & mask) == expected) ||
               edge->after.hi - epoch >= SHORT_LIMIT || edge->after.hi - edge->after.lo > 128) {
        r->flags |= BAD_DP;
    }
    if (r->plan.offer.hi - epoch > 64 || epoch - r->plan.clock.hi > 32 ||
        r->plan.clock.hi - r->plan.clock.lo > 128 || (int32_t)(epoch - r->before.ticks.hi) < 0 ||
        r->after.ticks.lo - epoch < SHORT_SETTLE || (int32_t)(r->ack_ticks.lo - r->after.ticks.hi) < 0 ||
        r->ack_ticks.hi - r->ack_ticks.lo > 128 || r->beam_before != r->beam_after ||
        vi[0] || vi[9] || vi[10] != fullsync_packet.v_start || !aligned)
        r->flags |= BAD_PACE;
}

static const struct signed_window fullsync_irq_times[SFR_NO_IRQ] FULLSYNC_DATA = {
    [SFR_BARE] = {50, 82},
    [SFR_NOP_PREFIX] = {50, 82},
    [SFR_LOADSYNC] = {62, 95},
    [SFR_PIPESYNC] = {88, 120},
};

FULLSYNC_CODE static struct signed_window fullsync_latency(const struct fullsync_row *r)
{
    const struct short_edge *const e = &r->plan.first;
    return (struct signed_window){
        e->before.hi ? (int32_t)(e->before.lo - r->plan.offer.hi) : 0,
        (int32_t)(e->after.hi - r->plan.offer.lo),
    };
}

FULLSYNC_CODE static void fullsync_score(void)
{
    accu_timing_relative();
    /* Cold repeats occasionally have one later bare IRQ with the same launch
       bracket and poll cadence. Require three visits at the ordinary edge. */
    const struct signed_window late_bare = {88, 120};
    unsigned late_bare_visits = 0;
    for (unsigned v = 0; v < SFR_VISITS; ++v) {
        const struct fullsync_row *const rows = fullsync_packet.rows + v * SFR_ARMS;
        struct signed_window shared = {0, INT32_MAX};
        struct signed_window irq[SFR_NO_IRQ];
        for (unsigned i = 0; i < SFR_ARMS; ++i) {
            const struct fullsync_row *const r = &rows[i];
            const int32_t lo = r->plan.offer.lo - r->plan.clock.hi;
            const int32_t hi = r->plan.offer.hi - r->plan.clock.lo;
            if (lo > shared.lo)
                shared.lo = lo;
            if (hi < shared.hi)
                shared.hi = hi;
            if (r->beam_before != rows[0].beam_before)
                fullsync_packet.flags |= BAD_PACE;
        }
        if (shared.lo > shared.hi) {
            fullsync_packet.flags |= BAD_PACE;
            continue;
        }
        for (unsigned list = 0; list < SFR_LISTS; ++list) {
            const unsigned key = list * SFR_OBSERVERS;
            const struct fullsync_row *const current_row = &rows[v & 1 ? SFR_ARMS - 1 - key : key];
            const struct signed_window current = fullsync_latency(current_row);
            if (!accu_timing_overlaps(current.lo, current.hi, 0, 40))
                fullsync_packet.flags |= BAD_REFERENCE;
            if (list == SFR_NO_IRQ)
                continue;
            const struct fullsync_row *const irq_row = v & 1 ? current_row - 1 : current_row + 1;
            irq[list] = fullsync_latency(irq_row);
            const struct signed_window ordinary = fullsync_irq_times[list];
            struct signed_window reference = ordinary;
            if ((irq[list].hi < ordinary.lo || irq[list].lo > ordinary.hi) &&
                list == SFR_BARE && irq[list].hi >= late_bare.lo && irq[list].lo <= late_bare.hi) {
                /* Preserve exactly one qualified late bare IRQ. Collect it
                   against its accepted band; later visits use the normal band. */
                if (++late_bare_visits == 1)
                    reference = late_bare;
            }
            if (!ACCU_TIMING_WINDOW(irq[list], reference))
                fullsync_packet.flags |= BAD_REFERENCE;
            if (!accu_timing_at_least((int64_t)irq[list].lo - current.hi, 1))
                fullsync_packet.flags |= SFR_BAD_ORDER;
        }
        if (!accu_timing_at_least((int64_t)irq[SFR_PIPESYNC].lo - irq[SFR_LOADSYNC].hi, 1) ||
            !accu_timing_at_least((int64_t)irq[SFR_PIPESYNC].lo - irq[SFR_NOP_PREFIX].hi, 1))
            fullsync_packet.flags |= SFR_BAD_ORDER;
    }
    if (late_bare_visits > 1)
        fullsync_packet.flags |= BAD_REFERENCE;
}

FULLSYNC_CODE static void short_fullsync(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_ai_video(result))
        return;
    memset(&fullsync_packet, 0, sizeof fullsync_packet);
    fullsync_packet.magic = SFR_MAGIC;
    fullsync_packet.stride = sizeof(struct fullsync_row);
    fullsync_packet.total = SFR_TOTAL;
    fullsync_packet.base = PhysicalAddr(commands);
    fullsync_packet.code = (uintptr_t)ACCU_SCRATCH(rdp_short_tmem_code);
    fullsync_packet.plan = (uintptr_t)&short_live;
    fullsync_packet.limit = SHORT_LIMIT;
    fullsync_packet.settle = SHORT_SETTLE;
    fullsync_packet.visits = SFR_VISITS;
    const size_t bytes = (accu_rdp_short_tmem_end - accu_rdp_short_tmem) * sizeof(uint32_t);
    const size_t refresh_bytes = (accu_rdp_short_refresh_end - accu_rdp_short_refresh) * sizeof(uint32_t);
    if (bytes > SHORT_REFRESH_CODE_OFFSET ||
        SHORT_REFRESH_CODE_OFFSET + refresh_bytes > ACCU_rdp_short_tmem_code_BYTES) {
        fullsync_packet.flags = BAD_SETUP;
        goto export;
    }
    accu_install_code(ACCU_SCRATCH(rdp_short_tmem_code), accu_rdp_short_tmem, bytes);
    uint8_t *const refresh_code = ACCU_SCRATCH(rdp_short_tmem_code) + SHORT_REFRESH_CODE_OFFSET;
    accu_install_code(refresh_code, accu_rdp_short_refresh, refresh_bytes);
    uint32_t *const clock = (uint32_t *)ACCU_SCRATCH(rdp_short_tmem_code) +
                            (accu_rdp_short_tmem_clock - accu_rdp_short_tmem);
    /* The phase gate performs the idle CLOCK read on its return. */
    const uint32_t skip = ((uintptr_t)refresh_code - (uintptr_t)(clock + 1)) / sizeof *clock;
    clock[0] = 0x10000000u | skip;
    clock[1] = 0;
    data_cache_hit_writeback(clock, 2 * sizeof *clock);
    inst_cache_hit_invalidate(clock, 2 * sizeof *clock);
    const uint32_t saved_sr = C0_STATUS();
    C0_WRITE_STATUS(saved_sr & ~1u);
    if (!prepare_quiet()) {
        fullsync_packet.flags = BAD_SETUP;
    } else {
        fullsync_packet.vi_control = vi[0];
        fullsync_packet.h_start = vi[9];
        fullsync_packet.v_start = vi[10];
        for (unsigned i = 0; i < SFR_TOTAL; ++i) {
            struct fullsync_row *const r = &fullsync_packet.rows[i];
            const unsigned slot = i % SFR_ARMS;
            r->visit = i / SFR_ARMS;
            const unsigned key = r->visit & 1 ? SFR_ARMS - 1 - slot : slot;
            r->list = key / SFR_OBSERVERS;
            r->observer = key % SFR_OBSERVERS;
            fullsync_trial(r);
            fullsync_packet.flags |= r->flags;
            if (r->flags & BAD_SETUP)
                break;
            ++fullsync_packet.complete;
            if (r->flags & BAD_DP)
                break;
        }
    }
    if (!fullsync_packet.flags && fullsync_packet.complete == SFR_TOTAL)
        fullsync_score();
    if (*mi & MI_DP)
        ack_dp();
    C0_WRITE_STATUS(saved_sr);
export:
    data_cache_hit_writeback(&fullsync_packet, sizeof fullsync_packet);
    accu_probe_capture(PROBE_ID, &fullsync_packet, sizeof fullsync_packet);
    accu_exact_scored(result, fullsync_packet.flags, BAD_REFERENCE | SFR_BAD_ORDER);
}
